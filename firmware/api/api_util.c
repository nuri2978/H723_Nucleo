/**
 * @file    api_util.c
 * @brief   Ortak API yardımcıları.
 */
#include "api/api_util.h"

/** @brief Gövdenin JSON nesnesi olduğunu doğrular ve ayrıştırır. */
bool api_parse_json(http_request_t *req, http_response_t *res, json_doc_t *doc)
{
    if (req->body == NULL || !json_parse(doc, (char *)req->body, req->body_len)) {
        http_send_error(res, 400, "Geçersiz JSON");
        return false;
    }
    return true;
}

/** @brief Hata ya da başarı yanıtı. */
void api_send_err(http_response_t *res, app_err_t err)
{
    if (app_ok(err)) {
        http_send_ok(res);
    } else {
        http_send_error(res, err.status, err.msg);
    }
}

/** @brief Yetki listesini yazar. */
void api_write_perms(json_writer_t *w, perm_mask_t perms)
{
    jw_arr_begin(w);
    for (unsigned i = 0; i < PERM_COUNT; i++) {
        if (perms & (1U << i)) {
            jw_str(w, perm_name(i));
        }
    }
    jw_arr_end(w);
}
