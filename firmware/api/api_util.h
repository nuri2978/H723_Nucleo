/**
 * @file    api_util.h
 * @brief   API işleyicileri için ortak yardımcılar.
 */
#ifndef API_UTIL_H
#define API_UTIL_H

#include "auth/perm.h"
#include "net/http.h"
#include "util/app_err.h"
#include "util/json_reader.h"

/**
 * @brief JSON gövdeyi ayrıştırır; hatalıysa 400 gönderir.
 * @return Başarılıysa true
 */
bool api_parse_json(http_request_t *req, http_response_t *res, json_doc_t *doc);

/** @brief app_err_t'yi HTTP hata yanıtı olarak gönderir (başarılıysa "{}"). */
void api_send_err(http_response_t *res, app_err_t err);

/** @brief Yetki maskesini ["dash","users",...] dizisi olarak yazar. */
void api_write_perms(json_writer_t *w, perm_mask_t perms);

#endif /* API_UTIL_H */
