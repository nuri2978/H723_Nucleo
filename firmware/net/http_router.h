/**
 * @file    http_router.h
 * @brief   Yol/metot eşleştirme ve yetki kontrolü ile istek dağıtımı.
 */
#ifndef HTTP_ROUTER_H
#define HTTP_ROUTER_H

#include "net/http.h"

typedef void (*http_handler_fn)(http_request_t *req, http_response_t *res);

/** @brief Yetki gereksinimi için özel değerler. */
#define ROUTE_PUBLIC   NULL     /* oturum gerekmez */
#define ROUTE_SESSION  ""       /* geçerli oturum yeterli */

/**
 * @brief Bir rota. Desende '*' tek bir yol segmentiyle eşleşir ve
 *        req->param'a kopyalanır (ör. "/api/scripts/x/bin").
 */
typedef struct {
    http_method_t   method;
    const char     *pattern;
    const char     *perm;       /* ROUTE_PUBLIC, ROUTE_SESSION veya yetki anahtarı */
    http_handler_fn handler;
} http_route_t;

/**
 * @brief İsteği uygun rotaya yönlendirir; 404/405/401/403 yanıtlarını üretir.
 */
void http_router_dispatch(http_request_t *req, http_response_t *res);

#endif /* HTTP_ROUTER_H */
