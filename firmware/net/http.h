/**
 * @file    http.h
 * @brief   Küçük HTTP/1.1 sunucusu: istek/yanıt tipleri ve yanıt yazma API'si.
 *
 * Tüm yanıtlar "Connection: close" ile gönderilir. JSON gövdeleri akış olarak
 * yazılır (Content-Length yok, gövde bağlantı kapanınca biter); böylece büyük
 * yanıtlar küçük sabit bir buffer'la üretilebilir.
 */
#ifndef HTTP_H
#define HTTP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "util/json_writer.h"

#define HTTP_PATH_MAX     96
#define HTTP_QUERY_MAX    64
#define HTTP_PARAM_MAX    32
#define HTTP_TOKEN_MAX    64
#define HTTP_ETAG_MAX     72
#define HTTP_CTYPE_MAX    48
#define HTTP_RES_BUF      1460      /* bir TCP segmenti */

struct netconn;

/** @brief Desteklenen HTTP metotları. */
typedef enum {
    HTTP_GET,
    HTTP_POST,
    HTTP_PUT,
    HTTP_DELETE,
    HTTP_OTHER
} http_method_t;

/** @brief İsteğin doğrulanmış oturum bilgisi (router doldurur). */
typedef struct {
    bool    valid;
    char    token[HTTP_TOKEN_MAX + 1];
    char    user[17];
    char    role[16];
    uint8_t perms;
} http_auth_t;

/** @brief Ayrıştırılmış istek. */
typedef struct {
    http_method_t method;
    char     path[HTTP_PATH_MAX];
    char     query[HTTP_QUERY_MAX];
    char     param[HTTP_PARAM_MAX];         /* rotadaki '*' segmenti */
    char     bearer[HTTP_TOKEN_MAX + 1];
    char     if_none_match[HTTP_ETAG_MAX];
    char     content_type[HTTP_CTYPE_MAX];
    uint32_t content_length;
    uint8_t *body;                          /* '\0' ile sonlandırılmış */
    uint32_t body_len;
    uint32_t remote_ip;                     /* ağ bayt sırası */
    uint32_t local_ip;                      /* isteğin geldiği yerel adres */
    http_auth_t auth;
} http_request_t;

/** @brief Yanıt yazma durumu. */
typedef struct {
    struct netconn *nc;
    uint16_t status;
    bool     started;
    bool     failed;
    uint16_t len;
    char     buf[HTTP_RES_BUF];
} http_response_t;

/**
 * @brief Durum satırını ve başlıkları yazar.
 * @param ctype          Content-Type (NULL ise eklenmez)
 * @param extra_headers  Ek başlıklar, her biri "\r\n" ile biten (NULL olabilir)
 * @param content_length < 0 ise Content-Length eklenmez
 */
void http_begin(http_response_t *res, uint16_t status, const char *ctype,
                const char *extra_headers, int32_t content_length);

/** @brief Gövdeye veri ekler; buffer dolunca ağa gönderir. */
void http_write(http_response_t *res, const void *data, size_t len);

/** @brief Buffer'da kalan veriyi gönderir. */
void http_flush(http_response_t *res);

/** @brief JSON yanıtı başlatır ve yazıcıyı yanıta bağlar. */
void http_json_begin(http_response_t *res, json_writer_t *w, uint16_t status);

/** @brief {"error":"msg"} gövdeli hata yanıtı gönderir. */
void http_send_error(http_response_t *res, uint16_t status, const char *msg);

/** @brief 200 ve "{}" gövdesi gönderir. */
void http_send_ok(http_response_t *res);

/**
 * @brief Sorgu dizgesinden tamsayı parametre okur (ör. "since=12").
 * @return Bulunamazsa def
 */
int32_t http_query_int(const http_request_t *req, const char *key, int32_t def);

/** @brief Content-Type JSON mu? */
bool http_is_json(const http_request_t *req);

/** @brief HTTP sunucusunu (dinleyici + worker task'lar) başlatır. */
void http_server_start(void);

#endif /* HTTP_H */
