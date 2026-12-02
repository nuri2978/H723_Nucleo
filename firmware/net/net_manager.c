/**
 * @file    net_manager.c
 * @brief   lwIP netif yaşam döngüsü, kalıcı ağ ayarı, DHCP yedeği ve rollback.
 *
 * Tüm zamanlanmış işler (gecikmeli uygulama, DHCP zaman aşımı, rollback süresi)
 * tek bir "NetMgr" task'ında 100 ms periyotla işlenir.
 */
#include "net/net_manager.h"

#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#include "lwip/dhcp.h"
#include "lwip/dns.h"
#include "lwip/ip4_addr.h"
#include "lwip/netif.h"
#include "lwip/prot/dhcp.h"
#include "lwip/tcpip.h"

#include "sys/clock.h"
#include "sys/log.h"
#include "sys/storage.h"
#include "util/fmt.h"
#include "util/json_reader.h"
#include "util/json_writer.h"
#include "util/net_validate.h"

#define NET_CFG_KEY       "cfg/net.json"
#define NET_CFG_JSON_MAX  256U
#define NETMGR_PERIOD_MS  100U

/** @brief Yönetici durumu (s_lock ile korunur). */
typedef struct {
    net_config_t active;        /* netif'e uygulanmış ayar */
    net_config_t saved;         /* flash'taki ayar */
    net_config_t pending;       /* uygulanmayı bekleyen */
    bool         has_pending;
    bool         pending_rollback;
    TickType_t   apply_at;
    bool         rollback_active;
    TickType_t   rollback_deadline;
    bool         dhcp_waiting;
    TickType_t   dhcp_deadline;
    bool         dhcp_fallback;
} net_state_t;

static struct netif      s_netif;
static net_state_t       s_st;
static SemaphoreHandle_t s_lock;
static char              s_hostname[NET_HOSTNAME_MAX + 1];   /* lwIP kalıcı işaretçi ister */

/* ======================================================================== */
/*  Kalıcı ayar (JSON)                                                        */
/* ======================================================================== */

/** @brief Fabrika ayarları. */
void net_config_defaults(net_config_t *cfg)
{
    memset(cfg, 0, sizeof *cfg);
    cfg->mode = NET_MODE_STATIC;
    cfg->ip   = PP_HTONL(LWIP_MAKEU32(192, 168, 10, 50));
    cfg->mask = PP_HTONL(LWIP_MAKEU32(255, 255, 255, 0));
    cfg->gw   = PP_HTONL(LWIP_MAKEU32(192, 168, 10, 1));
    cfg->dns  = PP_HTONL(LWIP_MAKEU32(192, 168, 10, 1));
    strcpy(cfg->host, "h723");
}

/** @brief Buffer'a yazan JSON sink bağlamı. */
typedef struct {
    char  *buf;
    size_t cap, len;
} sink_t;

/** @brief JSON çıktısını buffer'a ekler. */
static void sink_fn(void *ctx, const char *d, size_t n)
{
    sink_t *s = ctx;

    if (s->len + n < s->cap) {
        memcpy(s->buf + s->len, d, n);
        s->len += n;
    }
}

/** @brief Adres alanını "a.b.c.d" ya da 0 ise "" olarak yazar. */
static void kv_ip(json_writer_t *w, const char *k, uint32_t ip)
{
    char s[16] = "";

    if (ip != 0U) {
        fmt_ip(ip, s, sizeof s);
    }
    jw_kv_str(w, k, s);
}

/** @brief Ayarı "cfg/net.json" olarak kaydeder. */
static bool save_config(const net_config_t *cfg)
{
    char buf[NET_CFG_JSON_MAX];
    sink_t s = { buf, sizeof buf, 0 };
    json_writer_t w;

    jw_init(&w, sink_fn, &s);
    jw_obj_begin(&w);
    jw_kv_str(&w, "mode", cfg->mode == NET_MODE_DHCP ? "dhcp" : "static");
    kv_ip(&w, "ip", cfg->ip);
    kv_ip(&w, "mask", cfg->mask);
    kv_ip(&w, "gw", cfg->gw);
    kv_ip(&w, "dns", cfg->dns);
    jw_kv_str(&w, "host", cfg->host);
    jw_obj_end(&w);
    return storage_write(NET_CFG_KEY, buf, s.len) == STORAGE_OK;
}

/** @brief JSON'daki adres alanını okur ("" -> 0). */
static bool get_ip(json_doc_t *d, const char *key, uint32_t *ip)
{
    char s[16];

    if (!json_get_str(d, 0, key, s, sizeof s)) {
        return false;
    }
    if (s[0] == '\0') {
        *ip = 0;
        return true;
    }
    return fmt_parse_ip(s, ip) != 0;
}

/** @brief Kayıtlı ayarı yükler; yoksa/bozuksa varsayılanı döndürür. */
static void load_config(net_config_t *cfg)
{
    char buf[NET_CFG_JSON_MAX];
    char mode[8];
    json_doc_t d;
    net_config_t c;
    int len;

    net_config_defaults(cfg);
    len = storage_read(NET_CFG_KEY, buf, sizeof buf - 1U);
    if (len <= 0 || len >= (int)sizeof buf) {
        return;
    }
    buf[len] = '\0';
    c = *cfg;
    if (!json_parse(&d, buf, (size_t)len) || !json_get_str(&d, 0, "mode", mode, sizeof mode) ||
        !get_ip(&d, "ip", &c.ip) || !get_ip(&d, "mask", &c.mask) ||
        !get_ip(&d, "gw", &c.gw) || !get_ip(&d, "dns", &c.dns) ||
        !json_get_str(&d, 0, "host", c.host, sizeof c.host)) {
        log_printf("net: kayıtlı ayar bozuk, varsayılan kullanılıyor");
        return;
    }
    c.mode = (strcmp(mode, "dhcp") == 0) ? NET_MODE_DHCP : NET_MODE_STATIC;
    if (!app_ok(net_validate_static(c.ip, c.mask, c.gw)) || !net_hostname_valid(c.host)) {
        return;
    }
    *cfg = c;
}

/* ======================================================================== */
/*  Uygulama                                                                  */
/* ======================================================================== */

/** @brief Statik adresleri netif'e yazar (core kilidi altında). */
static void set_static_locked(const net_config_t *cfg)
{
    ip4_addr_t ip, mask, gw;
    ip_addr_t dns;

    ip.addr   = cfg->ip;
    mask.addr = cfg->mask;
    gw.addr   = cfg->gw;
    netif_set_addr(&s_netif, &ip, &mask, &gw);
    ip_addr_set_ip4_u32(&dns, cfg->dns);
    dns_setserver(0, &dns);
}

/**
 * @brief Ayarı netif'e uygular: DHCP'yi durdurur/başlatır, adresleri ve
 *        hostname'i ayarlar, SNTP'yi yeni ağ geçidiyle yeniden başlatır.
 */
static void apply_config(const net_config_t *cfg)
{
    char ip[16];

    LOCK_TCPIP_CORE();
    dhcp_release_and_stop(&s_netif);
    strcpy(s_hostname, cfg->host);
    netif_set_hostname(&s_netif, s_hostname);
    if (cfg->mode == NET_MODE_DHCP) {
        ip4_addr_t zero;
        ip4_addr_set_zero(&zero);
        netif_set_addr(&s_netif, &zero, &zero, &zero);
        dhcp_start(&s_netif);
    } else {
        set_static_locked(cfg);
    }
    UNLOCK_TCPIP_CORE();

    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_st.active        = *cfg;
    s_st.dhcp_fallback = false;
    s_st.dhcp_waiting  = (cfg->mode == NET_MODE_DHCP);
    s_st.dhcp_deadline = xTaskGetTickCount() + pdMS_TO_TICKS(NET_DHCP_TIMEOUT_MS);
    xSemaphoreGive(s_lock);

    fmt_ip(cfg->ip, ip, sizeof ip);
    log_printf("net: uygulandı: %s %s, host %s", cfg->mode == NET_MODE_DHCP ? "DHCP, yedek" : "statik",
               ip, cfg->host);
    if (cfg->mode == NET_MODE_STATIC) {
        clock_start_sntp(cfg->gw);
    }
}

/** @brief DHCP kira aldı mı? */
static bool dhcp_bound(void)
{
    struct dhcp *d;
    bool bound;

    LOCK_TCPIP_CORE();
    d = netif_dhcp_data(&s_netif);
    bound = (d != NULL && d->state == DHCP_STATE_BOUND);
    UNLOCK_TCPIP_CORE();
    return bound;
}

/**
 * @brief DHCP takibi: kira alındıysa SNTP'yi başlatır; 10 sn dolduysa yedek
 *        statik adrese geçer.
 */
static void handle_dhcp(TickType_t now)
{
    net_config_t cfg;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    const bool waiting = s_st.dhcp_waiting;
    const bool expired = (int32_t)(now - s_st.dhcp_deadline) >= 0;
    cfg = s_st.active;
    xSemaphoreGive(s_lock);
    if (!waiting) {
        return;
    }

    if (dhcp_bound()) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_st.dhcp_waiting = false;
        xSemaphoreGive(s_lock);
        clock_start_sntp(netif_ip4_gw(&s_netif)->addr);
        return;
    }
    if (expired && ethernetif_link().up) {
        LOCK_TCPIP_CORE();
        dhcp_release_and_stop(&s_netif);
        set_static_locked(&cfg);
        UNLOCK_TCPIP_CORE();
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_st.dhcp_waiting  = false;
        s_st.dhcp_fallback = true;
        xSemaphoreGive(s_lock);
        log_printf("net: DHCP 10 sn içinde yanıt vermedi, yedek statik adrese geçildi");
        clock_start_sntp(cfg.gw);
    }
}

/**
 * @brief Bekleyen ayarı uygular ve rollback süresini başlatır.
 */
static void handle_pending(TickType_t now)
{
    net_config_t cfg;
    bool rollback;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (!s_st.has_pending || (int32_t)(now - s_st.apply_at) < 0) {
        xSemaphoreGive(s_lock);
        return;
    }
    cfg = s_st.pending;
    rollback = s_st.pending_rollback;
    s_st.has_pending = false;
    xSemaphoreGive(s_lock);

    apply_config(&cfg);
    if (rollback) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_st.rollback_active   = true;
        s_st.rollback_deadline = xTaskGetTickCount() + pdMS_TO_TICKS(NET_ROLLBACK_MS);
        xSemaphoreGive(s_lock);
        log_printf("net: güvenli uygulama: 60 sn içinde yeni adresten giriş bekleniyor");
    } else if (save_config(&cfg)) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_st.saved = cfg;
        xSemaphoreGive(s_lock);
    }
}

/**
 * @brief Rollback süresi dolduysa kayıtlı (eski) ayara döner.
 */
static void handle_rollback(TickType_t now)
{
    net_config_t old;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (!s_st.rollback_active || (int32_t)(now - s_st.rollback_deadline) < 0) {
        xSemaphoreGive(s_lock);
        return;
    }
    s_st.rollback_active = false;
    old = s_st.saved;
    xSemaphoreGive(s_lock);

    log_printf("net: 60 sn içinde giriş olmadı, eski ayara dönülüyor");
    apply_config(&old);
}

/**
 * @brief NetMgr task'ı: zamanlanmış ağ işlerini yürütür.
 */
static void netmgr_task(void *arg)
{
    (void)arg;
    for (;;) {
        const TickType_t now = xTaskGetTickCount();

        handle_pending(now);
        handle_rollback(now);
        handle_dhcp(now);
        vTaskDelay(pdMS_TO_TICKS(NETMGR_PERIOD_MS));
    }
}

/* ======================================================================== */
/*  Genel API                                                                 */
/* ======================================================================== */

/** @brief tcpip_init tamamlandığında semaforu verir. */
static void tcpip_ready(void *arg)
{
    xSemaphoreGive((SemaphoreHandle_t)arg);
}

/** @brief Adres değiştiğinde log yazar (lwIP status callback). */
static void netif_status_cb(struct netif *nif)
{
    char ip[16];

    if (netif_is_up(nif) && !ip4_addr_isany_val(*netif_ip4_addr(nif))) {
        ip4addr_ntoa_r(netif_ip4_addr(nif), ip, sizeof ip);
        log_printf("net: IP %s", ip);
    }
}

/** @brief lwIP ve arayüzü başlatır, kayıtlı ayarı uygular. */
void net_init(void)
{
    SemaphoreHandle_t ready = xSemaphoreCreateBinary();
    ip4_addr_t zero;
    net_config_t cfg;

    s_lock = xSemaphoreCreateMutex();
    load_config(&cfg);
    s_st.saved = cfg;
    s_st.active = cfg;

    tcpip_init(tcpip_ready, ready);
    xSemaphoreTake(ready, portMAX_DELAY);
    vSemaphoreDelete(ready);

    ip4_addr_set_zero(&zero);
    LOCK_TCPIP_CORE();
    if (netif_add(&s_netif, &zero, &zero, &zero, NULL, ethernetif_init, tcpip_input) == NULL) {
        UNLOCK_TCPIP_CORE();
        log_printf("net: HATA, Ethernet başlatılamadı");
        return;
    }
    netif_set_default(&s_netif);
    netif_set_status_callback(&s_netif, netif_status_cb);
    netif_set_up(&s_netif);
    UNLOCK_TCPIP_CORE();

    apply_config(&cfg);
    ethernetif_start_task(&s_netif);
    xTaskCreate(netmgr_task, "NetMgr", 512, NULL, 3, NULL);
}

/** @brief Anlık durum. */
void net_get_status(net_status_t *st)
{
    memset(st, 0, sizeof *st);
    st->link = ethernetif_link();

    xSemaphoreTake(s_lock, portMAX_DELAY);
    st->mode = s_st.dhcp_fallback ? NET_MODE_STATIC : s_st.active.mode;
    st->dhcp_fallback = s_st.dhcp_fallback;
    st->rollback_pending = s_st.rollback_active || (s_st.has_pending && s_st.pending_rollback);
    xSemaphoreGive(s_lock);

    LOCK_TCPIP_CORE();
    memcpy(st->mac, s_netif.hwaddr, sizeof st->mac);
    st->ip   = netif_ip4_addr(&s_netif)->addr;
    st->mask = netif_ip4_netmask(&s_netif)->addr;
    st->gw   = netif_ip4_gw(&s_netif)->addr;
    st->dns  = ip_2_ip4(dns_getserver(0))->addr;

    struct dhcp *d = netif_dhcp_data(&s_netif);
    if (st->mode == NET_MODE_DHCP && d != NULL && d->state == DHCP_STATE_BOUND) {
        st->has_lease    = true;
        st->lease_server = ip_2_ip4(&d->server_ip_addr)->addr;
        st->lease_left_s = (d->t0_timeout > d->lease_used)
                         ? (uint32_t)(d->t0_timeout - d->lease_used) * DHCP_COARSE_TIMER_SECS : 0U;
    }
    UNLOCK_TCPIP_CORE();
}

/** @brief Hedef ayar: bekleyen varsa o, yoksa uygulanmış olan. */
void net_get_config(net_config_t *cfg)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *cfg = s_st.has_pending ? s_st.pending : s_st.active;
    xSemaphoreGive(s_lock);
}

/** @brief Ayarı doğrulayıp gecikmeli uygulamaya alır. */
app_err_t net_request_apply(const net_config_t *cfg, bool rollback)
{
    app_err_t err = net_validate_static(cfg->ip, cfg->mask, cfg->gw);

    if (!app_ok(err)) {
        return err;
    }
    if (!net_hostname_valid(cfg->host)) {
        return APP_ERR(400, "Geçersiz hostname (harf, rakam, -; en fazla 31)");
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_st.rollback_active) {
        /* Önceki güvenli uygulama onaylanmadan yenisi geldi: eski kayıt korunur. */
        s_st.rollback_active = false;
    }
    s_st.pending          = *cfg;
    s_st.pending_rollback = rollback;
    s_st.has_pending      = true;
    s_st.apply_at         = xTaskGetTickCount() + pdMS_TO_TICKS(NET_APPLY_DELAY_MS);
    xSemaphoreGive(s_lock);
    return APP_OK;
}

/** @brief Güvenli uygulamayı onaylar. */
void net_on_login(uint32_t local_ip)
{
    net_config_t cfg;
    bool commit = false;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_st.rollback_active && local_ip == netif_ip4_addr(&s_netif)->addr) {
        s_st.rollback_active = false;
        cfg = s_st.active;
        commit = true;
    }
    xSemaphoreGive(s_lock);

    if (commit && save_config(&cfg)) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_st.saved = cfg;
        xSemaphoreGive(s_lock);
        log_printf("net: yeni adresten giriş yapıldı, ayar kalıcı olarak kaydedildi");
    }
}
