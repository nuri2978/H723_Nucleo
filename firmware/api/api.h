/**
 * @file    api.h
 * @brief   REST API: rota tablosu ve uç işleyicileri.
 */
#ifndef API_H
#define API_H

#include <stddef.h>

#include "net/http_router.h"

extern const http_route_t g_api_routes[];
extern const size_t       g_api_route_count;

/**
 * @brief Bearer token'ı doğrular ve yetkiyi denetler.
 *        Başarısızsa 401/403 yanıtını kendisi gönderir.
 * @param perm ROUTE_SESSION ("") veya yetki anahtarı (ör. "dash")
 * @return İşleyici çağrılabilirse true
 */
bool api_authorize(http_request_t *req, http_response_t *res, const char *perm);

/* --- Web sayfası --------------------------------------------------------- */
void api_web_index(http_request_t *req, http_response_t *res);

/* --- Sistem -------------------------------------------------------------- */
void api_health(http_request_t *req, http_response_t *res);
void api_tasks(http_request_t *req, http_response_t *res);

/* --- Kimlik doğrulama ----------------------------------------------------- */
void api_login(http_request_t *req, http_response_t *res);
void api_logout(http_request_t *req, http_response_t *res);
void api_password(http_request_t *req, http_response_t *res);

/* --- Kullanıcılar / roller ---------------------------------------------- */
void api_users_list(http_request_t *req, http_response_t *res);
void api_users_add(http_request_t *req, http_response_t *res);
void api_users_update(http_request_t *req, http_response_t *res);
void api_users_delete(http_request_t *req, http_response_t *res);
void api_roles_get(http_request_t *req, http_response_t *res);
void api_roles_put(http_request_t *req, http_response_t *res);

/* --- Script'ler ----------------------------------------------------------- */
void api_scripts_list(http_request_t *req, http_response_t *res);
void api_scripts_get(http_request_t *req, http_response_t *res);
void api_scripts_save(http_request_t *req, http_response_t *res);
void api_scripts_put_bin(http_request_t *req, http_response_t *res);
void api_scripts_delete(http_request_t *req, http_response_t *res);
void api_script_run(http_request_t *req, http_response_t *res);
void api_script_stop(http_request_t *req, http_response_t *res);
void api_script_status(http_request_t *req, http_response_t *res);

/* --- Ağ -------------------------------------------------------------------- */
void api_net_get(http_request_t *req, http_response_t *res);
void api_net_put(http_request_t *req, http_response_t *res);

#endif /* API_H */
