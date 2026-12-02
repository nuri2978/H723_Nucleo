/**
 * @file    http_server.c
 * @brief   netconn tabanlı HTTP/1.1 sunucusu.
 *
 * Neden netconn? Sıralı (bloklayan) kod yazılabilir; 32 KB'lık modül
 * yüklemesi gibi gövdeler doğrudan okunur; raw API'deki callback durum
 * makinesine gerek kalmaz. Tasarım:
 *   - "HttpServer" task'ı accept() yapar, bağlantıyı kuyruğa koyar.
 *   - HTTP_WORKERS adet "HttpWrk" task'ı istekleri işler (arayüz health ve
 *     tasks uçlarını paralel çağırır).
 *   - Gövdeli istekler tek bir paylaşımlı body buffer'ı (mutex) kullanır.
 */
#include "net/http.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "FreeRTOS.h"
#include "queue.h"
#include "semphr.h"
#include "task.h"

#include "lwip/api.h"

#include "net/http_router.h"
#include "sys/log.h"

#define HTTP_PORT           80
#define HTTP_WORKERS        2
#define HTTP_HEAD_MAX       1536
#define HTTP_BODY_MAX       (40U * 1024U)
#define HTTP_RECV_TIMEOUT   5000
#define HTTP_QUEUE_LEN      6
#define HTTP_TASK_PRIO      3
#define HTTP_WORKER_STACK   2048U       /* word = 8 KB */

/** @brief Bağlantıdan bayt bayt/blok okuma için netbuf imleci. */
typedef struct {
    struct netconn *nc;
    struct netbuf  *nb;
    const uint8_t  *ptr;
    uint16_t        left;
} conn_reader_t;

/** @brief Her worker'ın kendine ait çalışma alanı (AXI SRAM, .bss). */
typedef struct {
    char            head[HTTP_HEAD_MAX];
    http_request_t  req;
    http_response_t res;
} http_worker_t;

static QueueHandle_t     s_conn_queue;
static SemaphoreHandle_t s_body_mutex;
static http_worker_t     s_workers[HTTP_WORKERS];
static uint8_t           s_body[HTTP_BODY_MAX + 1];

/* ======================================================================== */
/*  Yanıt                                                                     */
/* ======================================================================== */

/** @brief Durum koduna karşılık gelen kısa metni döndürür. */
static const char *status_text(uint16_t status)
{
    switch (status) {
    case 200: return "OK";
    case 304: return "Not Modified";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 409: return "Conflict";
    case 413: return "Payload Too Large";
    case 415: return "Unsupported Media Type";
    case 429: return "Too Many Requests";
    case 431: return "Request Header Fields Too Large";
    case 503: return "Service Unavailable";
    default:  return "Internal Server Error";
    }
}

/**
 * @brief Buffer'daki veriyi ağa yazar. NETCONN_COPY: buffer yeniden kullanılır.
 */
void http_flush(http_response_t *res)
{
    if (res->len > 0U && !res->failed) {
        if (netconn_write(res->nc, res->buf, res->len, NETCONN_COPY) != ERR_OK) {
            res->failed = true;
        }
    }
    res->len = 0;
}

/**
 * @brief Veriyi yanıt buffer'ına kopyalar; dolunca gönderir.
 */
void http_write(http_response_t *res, const void *data, size_t len)
{
    const uint8_t *p = data;

    while (len > 0U && !res->failed) {
        size_t room = sizeof res->buf - res->len;
        size_t n = len < room ? len : room;

        memcpy(res->buf + res->len, p, n);
        res->len = (uint16_t)(res->len + n);
        p += n;
        len -= n;
        if (res->len == sizeof res->buf) {
            http_flush(res);
        }
    }
}

/**
 * @brief Durum satırı ve başlıkları yazar. Yanıt başına yalnızca bir kez.
 */
void http_begin(http_response_t *res, uint16_t status, const char *ctype,
                const char *extra_headers, int32_t content_length)
{
    char line[96];
    int n;

    if (res->started) {
        return;
    }
    res->started = true;
    res->status  = status;

    n = snprintf(line, sizeof line, "HTTP/1.1 %u %s\r\nConnection: close\r\n",
                 status, status_text(status));
    http_write(res, line, (size_t)n);
    if (ctype != NULL) {
        n = snprintf(line, sizeof line, "Content-Type: %s\r\n", ctype);
        http_write(res, line, (size_t)n);
    }
    if (content_length >= 0) {
        n = snprintf(line, sizeof line, "Content-Length: %ld\r\n", (long)content_length);
        http_write(res, line, (size_t)n);
    }
    if (extra_headers != NULL) {
        http_write(res, extra_headers, strlen(extra_headers));
    }
    http_write(res, "\r\n", 2);
}

/** @brief JSON yazıcısının çıkışını yanıt gövdesine bağlayan sink. */
static void json_sink(void *ctx, const char *data, size_t len)
{
    http_write((http_response_t *)ctx, data, len);
}

/**
 * @brief JSON yanıtı başlatır (önbelleğe alınmaz).
 */
void http_json_begin(http_response_t *res, json_writer_t *w, uint16_t status)
{
    http_begin(res, status, "application/json; charset=utf-8", "Cache-Control: no-store\r\n", -1);
    jw_init(w, json_sink, res);
}

/**
 * @brief Arayüzün toast olarak göstereceği hata yanıtını gönderir.
 */
void http_send_error(http_response_t *res, uint16_t status, const char *msg)
{
    json_writer_t w;

    http_json_begin(res, &w, status);
    jw_obj_begin(&w);
    jw_kv_str(&w, "error", msg);
    jw_obj_end(&w);
}

/**
 * @brief Boş JSON nesnesiyle başarılı yanıt gönderir.
 */
void http_send_ok(http_response_t *res)
{
    json_writer_t w;

    http_json_begin(res, &w, 200);
    jw_obj_begin(&w);
    jw_obj_end(&w);
}

/* ======================================================================== */
/*  İstek yardımcıları                                                        */
/* ======================================================================== */

/**
 * @brief "a=1&since=5" biçimindeki sorgudan tamsayı değer okur.
 */
int32_t http_query_int(const http_request_t *req, const char *key, int32_t def)
{
    const size_t klen = strlen(key);
    const char *p = req->query;

    while (*p != '\0') {
        if (strncmp(p, key, klen) == 0 && p[klen] == '=') {
            return (int32_t)strtol(p + klen + 1U, NULL, 10);
        }
        p = strchr(p, '&');
        if (p == NULL) {
            break;
        }
        p++;
    }
    return def;
}

/** @brief İstek gövdesinin JSON olarak işaretlenip işaretlenmediğini döndürür. */
bool http_is_json(const http_request_t *req)
{
    return strncasecmp(req->content_type, "application/json", 16) == 0;
}

/* ======================================================================== */
/*  Ayrıştırma                                                                */
/* ======================================================================== */

/**
 * @brief Okuyucunun mevcut netbuf parçası bittiyse bir sonrakini getirir.
 * @return Veri varsa true, bağlantı kapandı/zaman aşımı ise false
 */
static bool reader_fill(conn_reader_t *r)
{
    void *data;
    u16_t len;

    while (r->left == 0U) {
        if (r->nb != NULL && netbuf_next(r->nb) >= 0) {
            netbuf_data(r->nb, &data, &len);
        } else {
            if (r->nb != NULL) {
                netbuf_delete(r->nb);
                r->nb = NULL;
            }
            if (netconn_recv(r->nc, &r->nb) != ERR_OK) {
                return false;
            }
            netbuf_data(r->nb, &data, &len);
        }
        r->ptr  = data;
        r->left = len;
    }
    return true;
}

/**
 * @brief Bağlantıdan en fazla len bayt okur.
 * @return Okunan bayt sayısı (len'den azsa bağlantı kesildi)
 */
static size_t reader_read(conn_reader_t *r, uint8_t *dst, size_t len)
{
    size_t got = 0;

    while (got < len && reader_fill(r)) {
        size_t n = len - got < r->left ? len - got : r->left;
        memcpy(dst + got, r->ptr, n);
        r->ptr += n;
        r->left = (uint16_t)(r->left - n);
        got += n;
    }
    return got;
}

/**
 * @brief Başlık bloğunu "\r\n\r\n" görülene kadar okur.
 * @return Başlık uzunluğu; hata/taşma için 0 (taşmada *overflow=true)
 */
static size_t read_head(conn_reader_t *r, char *head, size_t cap, bool *overflow)
{
    size_t n = 0;

    *overflow = false;
    while (reader_fill(r)) {
        if (n + 1U >= cap) {
            *overflow = true;
            return 0;
        }
        head[n++] = (char)*r->ptr++;
        r->left--;
        if (n >= 4U && memcmp(head + n - 4U, "\r\n\r\n", 4) == 0) {
            head[n] = '\0';
            return n;
        }
    }
    return 0;
}

/** @brief Metot adını enum'a çevirir. */
static http_method_t parse_method(const char *m)
{
    if (strcmp(m, "GET") == 0)    { return HTTP_GET; }
    if (strcmp(m, "POST") == 0)   { return HTTP_POST; }
    if (strcmp(m, "PUT") == 0)    { return HTTP_PUT; }
    if (strcmp(m, "DELETE") == 0) { return HTTP_DELETE; }
    return HTTP_OTHER;
}

/** @brief src'yi dst'ye en fazla cap-1 karakter olarak kopyalar. */
static void copy_trim(char *dst, size_t cap, const char *src, size_t len)
{
    while (len > 0U && (*src == ' ' || *src == '\t')) {
        src++;
        len--;
    }
    while (len > 0U && (src[len - 1U] == ' ' || src[len - 1U] == '\t')) {
        len--;
    }
    if (len >= cap) {
        len = cap - 1U;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

/**
 * @brief İstek satırını ve ilgili başlıkları ayrıştırır.
 * @return Geçerliyse true
 */
static bool parse_head(char *head, http_request_t *req)
{
    char *save = NULL;
    char *line = strtok_r(head, "\r\n", &save);
    char *method, *target, *q;

    if (line == NULL) {
        return false;
    }
    method = line;
    target = strchr(line, ' ');
    if (target == NULL) {
        return false;
    }
    *target++ = '\0';
    q = strchr(target, ' ');
    if (q == NULL) {
        return false;
    }
    *q = '\0';

    req->method = parse_method(method);
    q = strchr(target, '?');
    if (q != NULL) {
        *q++ = '\0';
        copy_trim(req->query, sizeof req->query, q, strlen(q));
    }
    if (strlen(target) >= sizeof req->path) {
        return false;
    }
    strcpy(req->path, target);

    while ((line = strtok_r(NULL, "\r\n", &save)) != NULL) {
        char *colon = strchr(line, ':');
        const char *val;

        if (colon == NULL) {
            continue;
        }
        *colon = '\0';
        val = colon + 1;
        if (strcasecmp(line, "Content-Length") == 0) {
            req->content_length = (uint32_t)strtoul(val, NULL, 10);
        } else if (strcasecmp(line, "Content-Type") == 0) {
            copy_trim(req->content_type, sizeof req->content_type, val, strlen(val));
        } else if (strcasecmp(line, "If-None-Match") == 0) {
            copy_trim(req->if_none_match, sizeof req->if_none_match, val, strlen(val));
        } else if (strcasecmp(line, "Authorization") == 0) {
            while (*val == ' ') {
                val++;
            }
            if (strncasecmp(val, "Bearer ", 7) == 0) {
                copy_trim(req->bearer, sizeof req->bearer, val + 7, strlen(val + 7));
            }
        }
    }
    return true;
}

/* ======================================================================== */
/*  Bağlantı işleme                                                           */
/* ======================================================================== */

/**
 * @brief Tek bir bağlantıyı baştan sona işler: oku, ayrıştır, yönlendir, yanıtla.
 */
static void handle_connection(http_worker_t *wk, struct netconn *nc)
{
    conn_reader_t   rd = { nc, NULL, NULL, 0 };
    http_request_t  *req = &wk->req;
    http_response_t *res = &wk->res;
    bool overflow;
    bool body_locked = false;
    ip_addr_t peer;
    u16_t port;

    memset(req, 0, sizeof *req);
    memset(res, 0, offsetof(http_response_t, buf));
    res->nc = nc;

    netconn_set_recvtimeout(nc, HTTP_RECV_TIMEOUT);
    if (netconn_peer(nc, &peer, &port) == ERR_OK) {
        req->remote_ip = ip_2_ip4(&peer)->addr;
    }
    if (netconn_addr(nc, &peer, &port) == ERR_OK) {
        req->local_ip = ip_2_ip4(&peer)->addr;
    }

    if (read_head(&rd, wk->head, sizeof wk->head, &overflow) == 0U) {
        if (overflow) {
            http_send_error(res, 431, "Başlık çok büyük");
        }
        goto done;
    }
    if (!parse_head(wk->head, req)) {
        http_send_error(res, 400, "Geçersiz istek");
        goto done;
    }

    if (req->content_length > 0U) {
        if (req->content_length > HTTP_BODY_MAX) {
            http_send_error(res, 413, "İstek gövdesi çok büyük");
            goto done;
        }
        xSemaphoreTake(s_body_mutex, portMAX_DELAY);
        body_locked = true;
        if (reader_read(&rd, s_body, req->content_length) != req->content_length) {
            goto done;
        }
        s_body[req->content_length] = '\0';
        req->body     = s_body;
        req->body_len = req->content_length;
    }

    http_router_dispatch(req, res);
    if (!res->started) {
        http_send_error(res, 500, "Yanıt üretilemedi");
    }

done:
    http_flush(res);
    if (body_locked) {
        xSemaphoreGive(s_body_mutex);
    }
    if (rd.nb != NULL) {
        netbuf_delete(rd.nb);
    }
}

/**
 * @brief Worker task: kuyruktan bağlantı alır, işler ve kapatır.
 */
static void http_worker_task(void *arg)
{
    http_worker_t *wk = arg;
    struct netconn *nc;

    for (;;) {
        if (xQueueReceive(s_conn_queue, &nc, portMAX_DELAY) == pdTRUE) {
            handle_connection(wk, nc);
            netconn_close(nc);
            netconn_delete(nc);
        }
    }
}

/**
 * @brief Dinleyici task: 80. portta bağlantı kabul eder ve worker'lara dağıtır.
 */
static void http_listen_task(void *arg)
{
    struct netconn *listener = netconn_new(NETCONN_TCP);
    struct netconn *nc;

    (void)arg;
    if (listener == NULL || netconn_bind(listener, IP_ADDR_ANY, HTTP_PORT) != ERR_OK ||
        netconn_listen(listener) != ERR_OK) {
        log_printf("http: dinleyici açılamadı");
        vTaskDelete(NULL);
        return;
    }
    log_printf("http: port %d dinleniyor", HTTP_PORT);

    for (;;) {
        if (netconn_accept(listener, &nc) != ERR_OK) {
            continue;
        }
        if (xQueueSend(s_conn_queue, &nc, pdMS_TO_TICKS(200)) != pdTRUE) {
            netconn_close(nc);      /* aşırı yük: bağlantıyı reddet */
            netconn_delete(nc);
        }
    }
}

/**
 * @brief Kuyruğu, body mutex'ini ve sunucu task'larını oluşturur.
 */
void http_server_start(void)
{
    static const char *const names[HTTP_WORKERS] = { "HttpWrk0", "HttpWrk1" };

    s_conn_queue = xQueueCreate(HTTP_QUEUE_LEN, sizeof(struct netconn *));
    s_body_mutex = xSemaphoreCreateMutex();

    for (int i = 0; i < HTTP_WORKERS; i++) {
        xTaskCreate(http_worker_task, names[i], HTTP_WORKER_STACK, &s_workers[i],
                    HTTP_TASK_PRIO, NULL);
    }
    xTaskCreate(http_listen_task, "HttpServer", 512, NULL, HTTP_TASK_PRIO, NULL);
}
