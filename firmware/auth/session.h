/**
 * @file    session.h
 * @brief   Web oturumları: 128 bit RNG token, 30 dk hareketsizlik zaman aşımı.
 *
 * Yetkiler giriş anında rolden kopyalanır; rol yetkisi değişikliği bir sonraki
 * girişte etkili olur (arayüzdeki bilgi mesajıyla uyumlu).
 */
#ifndef SESSION_H
#define SESSION_H

#include <stdbool.h>
#include <stdint.h>

#include "auth/perm.h"
#include "auth/user_db.h"

#define SESSION_MAX          8
#define SESSION_TOKEN_LEN    32          /* 128 bit hex */
#define SESSION_TIMEOUT_S    (30U * 60U)

/** @brief Doğrulanmış oturumun kopyası. */
typedef struct {
    char        token[SESSION_TOKEN_LEN + 1];
    char        user[USER_NAME_MAX + 1];
    char        role[ROLE_NAME_MAX + 1];
    perm_mask_t perms;
} session_info_t;

/** @brief Oturum tablosunu hazırlar. */
void session_init(void);

/**
 * @brief Yeni oturum açar (tablo doluysa en eski oturum düşer).
 * @param[out] out Token dahil oturum bilgisi
 */
void session_create(const char *user, const char *role, perm_mask_t perms, session_info_t *out);

/**
 * @brief Token'ı doğrular ve son etkinlik zamanını günceller.
 * @return Geçerliyse true
 */
bool session_lookup(const char *token, session_info_t *out);

/** @brief Oturumu kapatır. */
void session_remove(const char *token);

/** @brief Kullanıcının oturumlarını kapatır (except_token hariç, NULL olabilir). */
void session_remove_user(const char *user, const char *except_token);

#endif /* SESSION_H */
