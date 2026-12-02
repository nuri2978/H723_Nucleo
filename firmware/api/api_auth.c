/**
 * @file    api_auth.c
 * @brief   Kimlik doğrulama uçları ve yetki denetimi:
 *          POST /api/login, POST /api/logout, POST /api/password.
 */
#include <stdio.h>
#include <string.h>

#include "api/api.h"
#include "api/api_util.h"
#include "auth/ratelimit.h"
#include "auth/session.h"
#include "auth/user_db.h"
#include "net/net_manager.h"
#include "sys/log.h"
#include "util/fmt.h"
#include "util/sha256.h"

/**
 * @brief Bearer token'ı doğrular, oturumu isteğe bağlar ve yetkiyi denetler.
 */
bool api_authorize(http_request_t *req, http_response_t *res, const char *perm)
{
    session_info_t s;

    if (req->bearer[0] == '\0' || !session_lookup(req->bearer, &s)) {
        http_send_error(res, 401, "Oturum geçersiz veya süresi doldu");
        return false;
    }
    req->auth.valid = true;
    req->auth.perms = s.perms;
    strcpy(req->auth.token, s.token);
    strcpy(req->auth.user, s.user);
    strcpy(req->auth.role, s.role);
    secure_zero(&s, sizeof s);

    if (perm[0] != '\0' && (req->auth.perms & perm_from_name(perm)) == 0U) {
        http_send_error(res, 403, "Yetki yok");
        return false;
    }
    return true;
}

/**
 * @brief Giriş: {user,pass} -> {token,user,role,perms:[...]}.
 *        Hatalı girişte 403 döner (401 arayüzde "oturum sona erdi" anlamına gelir).
 */
void api_login(http_request_t *req, http_response_t *res)
{
    json_doc_t doc;
    char user[USER_NAME_MAX + 1], pass[USER_PASS_MAX + 1];
    user_info_t info;
    session_info_t s;
    json_writer_t w;
    char msg[64];
    uint32_t wait;

    if (!api_parse_json(req, res, &doc)) {
        return;
    }
    if (!json_get_str(&doc, 0, "user", user, sizeof user) ||
        !json_get_str(&doc, 0, "pass", pass, sizeof pass)) {
        http_send_error(res, 403, "Kullanıcı adı veya şifre hatalı");
        return;
    }

    wait = ratelimit_check(req->remote_ip);
    if (wait > 0U) {
        snprintf(msg, sizeof msg, "Çok fazla hatalı deneme, %lu sn bekleyin", (unsigned long)wait);
        http_send_error(res, 429, msg);
        secure_zero(pass, sizeof pass);
        return;
    }

    const bool ok = userdb_verify(user, pass, &info);
    secure_zero(pass, sizeof pass);
    if (!ok) {
        char ip[16];
        ratelimit_fail(req->remote_ip);
        fmt_ip(req->remote_ip, ip, sizeof ip);
        log_printf("auth: hatalı giriş '%s' (%s)", user, ip);
        http_send_error(res, 403, "Kullanıcı adı veya şifre hatalı");
        return;
    }

    ratelimit_success(req->remote_ip);
    session_create(info.name, info.role, userdb_role_perms(info.role), &s);
    userdb_touch_login(info.name);
    net_on_login(req->local_ip);

    http_json_begin(res, &w, 200);
    jw_obj_begin(&w);
    jw_kv_str(&w, "token", s.token);
    jw_kv_str(&w, "user", s.user);
    jw_kv_str(&w, "role", s.role);
    jw_key(&w, "perms");
    api_write_perms(&w, s.perms);
    jw_obj_end(&w);
    secure_zero(&s, sizeof s);
}

/**
 * @brief Çıkış: oturumu kapatır.
 */
void api_logout(http_request_t *req, http_response_t *res)
{
    session_remove(req->auth.token);
    http_send_ok(res);
}

/**
 * @brief Kendi şifresini değiştirme: {old,new}. Diğer oturumlar kapatılır.
 */
void api_password(http_request_t *req, http_response_t *res)
{
    json_doc_t doc;
    char old_pass[USER_PASS_MAX + 1], new_pass[USER_PASS_MAX + 2];
    user_info_t info;
    app_err_t err;

    if (!api_parse_json(req, res, &doc)) {
        return;
    }
    if (!json_get_str(&doc, 0, "old", old_pass, sizeof old_pass) ||
        !json_get_str(&doc, 0, "new", new_pass, sizeof new_pass)) {
        http_send_error(res, 400, "Eksik alan");
        return;
    }
    if (!userdb_verify(req->auth.user, old_pass, &info)) {
        http_send_error(res, 400, "Mevcut şifre hatalı");
    } else {
        err = userdb_set_pass(req->auth.user, new_pass);
        if (app_ok(err)) {
            session_remove_user(req->auth.user, req->auth.token);
            http_send_ok(res);
        } else {
            api_send_err(res, err);
        }
    }
    secure_zero(old_pass, sizeof old_pass);
    secure_zero(new_pass, sizeof new_pass);
}
