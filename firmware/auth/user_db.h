/**
 * @file    user_db.h
 * @brief   Kullanıcı ve rol veritabanı (web arayüzü ve UART terminali ortak).
 *
 * Şifreler PBKDF2-HMAC-SHA256 ile (kullanıcı başına 16 bayt rastgele salt)
 * saklanır. İterasyon sayısı kayıtla birlikte tutulur; böylece varsayılan
 * değiştirildiğinde eski hash'ler geçerli kalır.
 *
 * Kalıcı anahtarlar: "cfg/users.bin", "cfg/roles.json".
 */
#ifndef USER_DB_H
#define USER_DB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "auth/perm.h"
#include "util/app_err.h"

#define USER_NAME_MAX     16
#define USER_PASS_MIN     8
#define USER_PASS_MAX     64
#define USER_MAX_COUNT    8
#define ROLE_NAME_MAX     15
#define ROLE_COUNT        3

#ifndef PBKDF2_ITERATIONS
#define PBKDF2_ITERATIONS 30000U    /* hedef ~100-300 ms; açılışta ölçülüp loglanır */
#endif

/** @brief Kullanıcı bilgisi (hash'siz, dışarıya verilen kopya). */
typedef struct {
    char     name[USER_NAME_MAX + 1];
    char     role[ROLE_NAME_MAX + 1];
    uint32_t last_login;            /* unix, 0 = hiç */
} user_info_t;

/** @brief Veritabanını yükler; yoksa varsayılanları (admin/admin123) oluşturur. */
void userdb_init(void);

/** @brief Kullanıcıları ve rolleri fabrika ayarlarına döndürür. */
void userdb_factory_reset(void);

/**
 * @brief Kullanıcı adı/şifre doğrular (sabit zamanlı; kullanıcı yoksa da PBKDF2 çalışır).
 * @param[out] info Başarılıysa kullanıcı bilgisi
 */
bool userdb_verify(const char *name, const char *pass, user_info_t *info);

/** @brief Başarılı girişin zamanını kaydeder. */
void userdb_touch_login(const char *name);

/** @brief Kullanıcıları listeler; sayıyı döndürür. */
size_t userdb_list(user_info_t *out, size_t max);

/** @brief Kullanıcının bilgisini getirir. */
bool userdb_get(const char *name, user_info_t *info);

/** @brief Yeni kullanıcı ekler (ad/şifre/rol doğrulamalarıyla). */
app_err_t userdb_add(const char *name, const char *pass, const char *role);

/** @brief Rol değiştirir (son admin korunur). */
app_err_t userdb_set_role(const char *name, const char *role);

/** @brief Şifre değiştirir. */
app_err_t userdb_set_pass(const char *name, const char *pass);

/** @brief Kullanıcı siler (kendini ve son admin'i silemez). */
app_err_t userdb_delete(const char *name, const char *actor);

/** @brief i. rolün adı ("admin", "operator", "viewer"). */
const char *userdb_role_name(unsigned i);

/** @brief Rolün yetki maskesi; bilinmeyen rol için 0. */
perm_mask_t userdb_role_perms(const char *role);

/** @brief Tüm rollerin yetkilerini günceller (admin her zaman PERM_ALL). */
app_err_t userdb_set_role_perms(const perm_mask_t perms[ROLE_COUNT]);

/** @brief Kullanıcı adı kuralı: ^[a-zA-Z0-9_.-]{3,16}$ */
bool userdb_name_valid(const char *name);

/** @brief Açılışta PBKDF2 süresini ölçüp loglar. */
void userdb_benchmark(void);

#endif /* USER_DB_H */
