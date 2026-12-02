/**
 * @file    api_auth.c
 * @brief   Oturum/yetki denetimi.
 *
 * ADIM 2: Kimlik doğrulama henüz yok; tüm istekler kabul edilir.
 *         Adım 3'te oturum tablosu ve RBAC ile değiştirilecek.
 */
#include "api/api.h"

/**
 * @brief Geçici: her isteğe izin verir.
 */
bool api_authorize(http_request_t *req, http_response_t *res, const char *perm)
{
    (void)req;
    (void)res;
    (void)perm;
    return true;
}
