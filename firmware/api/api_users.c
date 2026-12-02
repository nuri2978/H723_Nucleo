/**
 * @file    api_users.c
 * @brief   Kullanıcı ve rol yönetimi uçları (yetki: users).
 */
#include <string.h>

#include "api/api.h"
#include "api/api_util.h"
#include "auth/session.h"
#include "auth/user_db.h"
#include "sys/clock.h"
#include "util/sha256.h"

/**
 * @brief GET /api/users -> {users:[{name,role,last}]}
 */
void api_users_list(http_request_t *req, http_response_t *res)
{
    user_info_t users[USER_MAX_COUNT];
    const size_t n = userdb_list(users, USER_MAX_COUNT);
    json_writer_t w;
    char last[20];

    (void)req;
    http_json_begin(res, &w, 200);
    jw_obj_begin(&w);
    jw_key(&w, "users");
    jw_arr_begin(&w);
    for (size_t i = 0; i < n; i++) {
        clock_format(users[i].last_login, last, sizeof last);
        jw_obj_begin(&w);
        jw_kv_str(&w, "name", users[i].name);
        jw_kv_str(&w, "role", users[i].role);
        jw_kv_str(&w, "last", last);
        jw_obj_end(&w);
    }
    jw_arr_end(&w);
    jw_obj_end(&w);
}

/**
 * @brief POST /api/users {name,pass,role}
 */
void api_users_add(http_request_t *req, http_response_t *res)
{
    json_doc_t doc;
    char name[USER_NAME_MAX + 2], pass[USER_PASS_MAX + 2], role[ROLE_NAME_MAX + 1];

    if (!api_parse_json(req, res, &doc)) {
        return;
    }
    if (!json_get_str(&doc, 0, "name", name, sizeof name)) {
        http_send_error(res, 400, "Geçersiz kullanıcı adı");
        return;
    }
    if (!json_get_str(&doc, 0, "pass", pass, sizeof pass)) {
        http_send_error(res, 400, "Şifre en fazla 64 karakter");
        return;
    }
    if (!json_get_str(&doc, 0, "role", role, sizeof role)) {
        http_send_error(res, 400, "Geçersiz rol");
        return;
    }
    api_send_err(res, userdb_add(name, pass, role));
    secure_zero(pass, sizeof pass);
}

/**
 * @brief PUT /api/users/{name} {role} veya {pass}.
 *        Rol değişince kullanıcının oturumları kapatılır; şifre sıfırlanınca da.
 */
void api_users_update(http_request_t *req, http_response_t *res)
{
    json_doc_t doc;
    char role[ROLE_NAME_MAX + 1], pass[USER_PASS_MAX + 2];
    app_err_t err;

    if (!api_parse_json(req, res, &doc)) {
        return;
    }
    if (json_obj_get(&doc, 0, "role") >= 0) {
        if (!json_get_str(&doc, 0, "role", role, sizeof role)) {
            http_send_error(res, 400, "Geçersiz rol");
            return;
        }
        err = userdb_set_role(req->param, role);
    } else if (json_obj_get(&doc, 0, "pass") >= 0) {
        if (!json_get_str(&doc, 0, "pass", pass, sizeof pass)) {
            http_send_error(res, 400, "Şifre en fazla 64 karakter");
            return;
        }
        err = userdb_set_pass(req->param, pass);
        secure_zero(pass, sizeof pass);
    } else {
        http_send_error(res, 400, "role ya da pass gerekli");
        return;
    }
    if (app_ok(err)) {
        session_remove_user(req->param, req->auth.token);
    }
    api_send_err(res, err);
}

/**
 * @brief DELETE /api/users/{name}
 */
void api_users_delete(http_request_t *req, http_response_t *res)
{
    app_err_t err = userdb_delete(req->param, req->auth.user);

    if (app_ok(err)) {
        session_remove_user(req->param, NULL);
    }
    api_send_err(res, err);
}

/**
 * @brief GET /api/roles -> {roles:{admin:[..],operator:[..],viewer:[..]}}
 */
void api_roles_get(http_request_t *req, http_response_t *res)
{
    json_writer_t w;

    (void)req;
    http_json_begin(res, &w, 200);
    jw_obj_begin(&w);
    jw_key(&w, "roles");
    jw_obj_begin(&w);
    for (unsigned r = 0; r < ROLE_COUNT; r++) {
        jw_key(&w, userdb_role_name(r));
        api_write_perms(&w, userdb_role_perms(userdb_role_name(r)));
    }
    jw_obj_end(&w);
    jw_obj_end(&w);
}

/**
 * @brief PUT /api/roles {rol:[yetkiler]}. Gönderilmeyen roller değişmez;
 *        admin her zaman tüm yetkilere sahiptir.
 */
void api_roles_put(http_request_t *req, http_response_t *res)
{
    json_doc_t doc;
    perm_mask_t perms[ROLE_COUNT];

    if (!api_parse_json(req, res, &doc)) {
        return;
    }
    for (unsigned r = 0; r < ROLE_COUNT; r++) {
        perms[r] = userdb_role_perms(userdb_role_name(r));
    }
    for (int i = 1, k = 0; k < doc.tok[0].size && i < doc.count; k++) {
        char *role, *perm;
        int r = -1;

        if (!json_tok_str(&doc, i, &role, NULL)) {
            http_send_error(res, 400, "Geçersiz JSON");
            return;
        }
        for (unsigned x = 0; x < ROLE_COUNT; x++) {
            if (strcmp(role, userdb_role_name(x)) == 0) {
                r = (int)x;
            }
        }
        const int arr = i + 1;
        if (r < 0 || arr >= doc.count || doc.tok[arr].type != JSMN_ARRAY) {
            http_send_error(res, 400, "Geçersiz rol tanımı");
            return;
        }
        perms[r] = 0;
        for (int j = arr + 1, m = 0; m < doc.tok[arr].size; m++, j = json_skip(&doc, j)) {
            if (!json_tok_str(&doc, j, &perm, NULL) || perm_from_name(perm) == 0U) {
                http_send_error(res, 400, "Bilinmeyen yetki");
                return;
            }
            perms[r] |= perm_from_name(perm);
        }
        i = json_skip(&doc, arr);
    }
    api_send_err(res, userdb_set_role_perms(perms));
}
