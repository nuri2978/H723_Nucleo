/**
 * @file    http_router.c
 * @brief   Rota tablosu üzerinden istek dağıtımı.
 */
#include "net/http_router.h"

#include <string.h>

#include "api/api.h"

/**
 * @brief Yolu desenle karşılaştırır; '*' segmentini param'a yazar.
 * @return Eşleşirse true
 */
static bool match_pattern(const char *pattern, const char *path, char *param, size_t cap)
{
    while (*pattern != '\0' && *path != '\0') {
        if (*pattern == '*') {
            size_t n = 0;

            while (path[n] != '\0' && path[n] != '/') {
                n++;
            }
            if (n == 0U || n >= cap) {
                return false;
            }
            memcpy(param, path, n);
            param[n] = '\0';
            path += n;
            pattern++;
            continue;
        }
        if (*pattern != *path) {
            return false;
        }
        pattern++;
        path++;
    }
    return *pattern == '\0' && *path == '\0';
}

/**
 * @brief Rotayı bulur, yetkiyi denetler ve işleyiciyi çağırır.
 */
void http_router_dispatch(http_request_t *req, http_response_t *res)
{
    bool path_found = false;

    for (size_t i = 0; i < g_api_route_count; i++) {
        const http_route_t *r = &g_api_routes[i];

        if (!match_pattern(r->pattern, req->path, req->param, sizeof req->param)) {
            continue;
        }
        path_found = true;
        if (r->method != req->method) {
            continue;
        }
        if (r->perm != ROUTE_PUBLIC && !api_authorize(req, res, r->perm)) {
            return;     /* 401/403 yanıtı gönderildi */
        }
        r->handler(req, res);
        return;
    }

    if (path_found) {
        http_send_error(res, 405, "Desteklenmeyen metot");
    } else {
        http_send_error(res, 404, "Bulunamadı");
    }
}
