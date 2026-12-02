/**
 * @file    user_db.c
 * @brief   Kullanıcı/rol veritabanı gerçekleştirimi.
 */
#include "auth/user_db.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#include "port.h"
#include "sys/clock.h"
#include "sys/log.h"
#include "sys/storage.h"
#include "util/json_reader.h"
#include "util/json_writer.h"
#include "util/sha256.h"

#define USERS_KEY        "cfg/users.bin"
#define ROLES_KEY        "cfg/roles.json"
#define USERS_MAGIC      0x31525355UL       /* "USR1" */
#define SALT_LEN         16U
#define HASH_LEN         32U
#define ROLES_JSON_MAX   1024U
#define ROLES_VERSION    2           /* 2: ayrıntılı yetkiler (fw_*, monitor, settings...) */

#define DEFAULT_ADMIN_USER "admin"
#define DEFAULT_ADMIN_PASS "admin123"

/** @brief Kalıcı kullanıcı kaydı. */
typedef struct {
    char     name[USER_NAME_MAX + 1];
    char     role[ROLE_NAME_MAX + 1];
    uint8_t  salt[SALT_LEN];
    uint8_t  hash[HASH_LEN];
    uint32_t iterations;
    uint32_t last_login;
} user_rec_t;

/** @brief "cfg/users.bin" içeriği. */
typedef struct {
    uint32_t   magic;
    uint32_t   count;
    user_rec_t users[USER_MAX_COUNT];
} users_file_t;

static const char *const k_role_names[ROLE_COUNT] = { "admin", "operator", "viewer" };
static const perm_mask_t k_default_perms[ROLE_COUNT] = {
    PERM_ALL,
    /* operator: script'ler, izleme, ayarlar, uygulamayı başlatma, yeniden başlatma */
    PERM_DASH | PERM_SCRIPT_VIEW | PERM_SCRIPT_EDIT | PERM_SCRIPT_RUN | PERM_MONITOR |
        PERM_SETTINGS | PERM_FW_START | PERM_REBOOT,
    /* viewer: yalnızca görüntüleme */
    PERM_DASH | PERM_SCRIPT_VIEW | PERM_MONITOR,
};

static SemaphoreHandle_t s_mutex;
static users_file_t      s_db;
static perm_mask_t       s_role_perms[ROLE_COUNT];

/* ======================================================================== */
/*  Yardımcılar                                                               */
/* ======================================================================== */

/** @brief Veritabanı kilidini alır. */
static void lock(void)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
}

/** @brief Veritabanı kilidini bırakır. */
static void unlock(void)
{
    xSemaphoreGive(s_mutex);
}

/** @brief Kullanıcıyı adına göre bulur (kilit altında). */
static user_rec_t *find_user(const char *name)
{
    for (uint32_t i = 0; i < s_db.count; i++) {
        if (strcmp(s_db.users[i].name, name) == 0) {
            return &s_db.users[i];
        }
    }
    return NULL;
}

/** @brief Rol indeksini bulur; yoksa -1. */
static int role_index(const char *role)
{
    for (int i = 0; i < (int)ROLE_COUNT; i++) {
        if (strcmp(role, k_role_names[i]) == 0) {
            return i;
        }
    }
    return -1;
}

/** @brief "admin" rolündeki kullanıcı sayısı (kilit altında). */
static uint32_t admin_count(void)
{
    uint32_t n = 0;

    for (uint32_t i = 0; i < s_db.count; i++) {
        n += (strcmp(s_db.users[i].role, "admin") == 0) ? 1U : 0U;
    }
    return n;
}

/** @brief Yeni salt üretip şifrenin hash'ini hesaplar (kilit dışında çağrılmalı). */
static void hash_password(const char *pass, uint8_t salt[SALT_LEN], uint8_t hash[HASH_LEN])
{
    for (uint32_t i = 0; i < SALT_LEN; i += 4U) {
        const uint32_t r = port_rng_u32();
        memcpy(salt + i, &r, (SALT_LEN - i) < 4U ? (SALT_LEN - i) : 4U);
    }
    pbkdf2_sha256((const uint8_t *)pass, strlen(pass), salt, SALT_LEN, PBKDF2_ITERATIONS, hash, HASH_LEN);
}

/** @brief Kullanıcı tablosunu flash'a yazar (kilit altında). */
static app_err_t save_users(void)
{
    s_db.magic = USERS_MAGIC;
    if (storage_write(USERS_KEY, &s_db, sizeof s_db) != STORAGE_OK) {
        return APP_ERR(500, "Kayıt hatası (depolama)");
    }
    return APP_OK;
}

/** @brief Kullanıcı kaydını dışa verilecek bilgiye kopyalar. */
static void to_info(const user_rec_t *u, user_info_t *info)
{
    memcpy(info->name, u->name, sizeof info->name);
    memcpy(info->role, u->role, sizeof info->role);
    info->last_login = u->last_login;
}

/** @brief Şifre uzunluk kuralı. */
static app_err_t check_pass(const char *pass)
{
    const size_t n = strlen(pass);

    if (n < USER_PASS_MIN) {
        return APP_ERR(400, "Şifre en az 8 karakter");
    }
    if (n > USER_PASS_MAX) {
        return APP_ERR(400, "Şifre en fazla 64 karakter");
    }
    return APP_OK;
}

/* ======================================================================== */
/*  Roller                                                                    */
/* ======================================================================== */

/** @brief JSON yazıcı sink'i: sabit buffer'a ekler. */
typedef struct {
    char  *buf;
    size_t cap, len;
} buf_sink_t;

/** @brief Buffer sink'ine veri ekler (taşarsa keser). */
static void buf_sink(void *ctx, const char *d, size_t n)
{
    buf_sink_t *s = ctx;

    if (s->len + n < s->cap) {
        memcpy(s->buf + s->len, d, n);
        s->len += n;
        s->buf[s->len] = '\0';
    }
}

/** @brief Rol yetkilerini "cfg/roles.json" olarak kaydeder. */
static app_err_t save_roles(void)
{
    char buf[ROLES_JSON_MAX];
    buf_sink_t sink = { buf, sizeof buf, 0 };
    json_writer_t w;

    jw_init(&w, buf_sink, &sink);
    jw_obj_begin(&w);
    jw_kv_int(&w, "v", ROLES_VERSION);
    for (unsigned r = 0; r < ROLE_COUNT; r++) {
        jw_key(&w, k_role_names[r]);
        jw_arr_begin(&w);
        for (unsigned p = 0; p < PERM_COUNT; p++) {
            if (s_role_perms[r] & (1U << p)) {
                jw_str(&w, perm_name(p));
            }
        }
        jw_arr_end(&w);
    }
    jw_obj_end(&w);
    return storage_write(ROLES_KEY, buf, sink.len) == STORAGE_OK ? APP_OK
                                                                 : APP_ERR(500, "Kayıt hatası (depolama)");
}

/** @brief "cfg/roles.json" dosyasını yükler; yoksa/bozuksa varsayılanlar. */
static void load_roles(void)
{
    static char buf[ROLES_JSON_MAX];
    json_doc_t doc;
    int32_t version = 1;
    int len;

    memcpy(s_role_perms, k_default_perms, sizeof s_role_perms);
    len = storage_read(ROLES_KEY, buf, sizeof buf - 1U);
    if (len <= 0 || len >= (int)sizeof buf) {
        return;
    }
    buf[len] = '\0';
    if (!json_parse(&doc, buf, (size_t)len)) {
        return;
    }
    (void)json_get_int(&doc, 0, "v", &version);
    for (unsigned r = 1; r < ROLE_COUNT; r++) {       /* admin her zaman tümü */
        int arr = json_obj_get(&doc, 0, k_role_names[r]);
        perm_mask_t m = 0;

        if (arr < 0 || doc.tok[arr].type != JSMN_ARRAY) {
            continue;
        }
        for (int i = arr + 1, k = 0; k < doc.tok[arr].size; k++, i = json_skip(&doc, i)) {
            char *s;
            if (json_tok_str(&doc, i, &s, NULL)) {
                m |= perm_from_name(s);
                if (version < ROLES_VERSION && strcmp(s, "firmware") == 0) {
                    m |= PERM_FW_ANY;           /* eski tek yetki: güncelle/başlat/sil */
                }
            }
        }
        if (version < ROLES_VERSION) {
            /* Eski kayıt (6 yetki): yeni ayrıntılı yetkiler rolün varsayılanından
             * gelir; eski "users" yetkisi sistem yönetimini de kapsıyordu. */
            m |= k_default_perms[r] & (perm_mask_t)~(PERM_DASH | PERM_SCRIPT_ANY | PERM_USERS);
            if ((m & PERM_USERS) != 0U) {
                m |= PERM_SETTINGS | PERM_REBOOT | PERM_FACTORY;
            }
        }
        s_role_perms[r] = m;
    }
    s_role_perms[0] = PERM_ALL;
}

/* ======================================================================== */
/*  Genel API                                                                 */
/* ======================================================================== */

/** @brief Varsayılan admin kullanıcısını oluşturur (kilit altında). */
static void create_default_users(void)
{
    user_rec_t *u = &s_db.users[0];

    memset(&s_db, 0, sizeof s_db);
    strcpy(u->name, DEFAULT_ADMIN_USER);
    strcpy(u->role, "admin");
    u->iterations = PBKDF2_ITERATIONS;
    hash_password(DEFAULT_ADMIN_PASS, u->salt, u->hash);
    s_db.count = 1;
    (void)save_users();
    log_printf("userdb: varsayılan kullanıcı oluşturuldu (admin)");
}

/** @brief Veritabanını yükler veya oluşturur. */
void userdb_init(void)
{
    s_mutex = xSemaphoreCreateMutex();
    lock();
    if (storage_read(USERS_KEY, &s_db, sizeof s_db) != (int)sizeof s_db ||
        s_db.magic != USERS_MAGIC || s_db.count == 0U || s_db.count > USER_MAX_COUNT) {
        create_default_users();
    }
    load_roles();
    unlock();
    log_printf("userdb: %lu kullanıcı", (unsigned long)s_db.count);
}

/** @brief Kullanıcıları ve rolleri siler, varsayılanları oluşturur. */
void userdb_factory_reset(void)
{
    (void)storage_delete(ROLES_KEY);
    lock();
    create_default_users();
    memcpy(s_role_perms, k_default_perms, sizeof s_role_perms);
    unlock();
}

/** @brief Şifre doğrulama (zamanlama farkı oluşturmadan). */
bool userdb_verify(const char *name, const char *pass, user_info_t *info)
{
    uint8_t salt[SALT_LEN], hash[HASH_LEN], calc[HASH_LEN];
    uint32_t iters = PBKDF2_ITERATIONS;
    bool found = false;
    user_rec_t *u;

    memset(salt, 0xA5, sizeof salt);
    memset(hash, 0, sizeof hash);
    lock();
    u = find_user(name);
    if (u != NULL) {
        memcpy(salt, u->salt, sizeof salt);
        memcpy(hash, u->hash, sizeof hash);
        iters = u->iterations;
        to_info(u, info);
        found = true;
    }
    unlock();

    pbkdf2_sha256((const uint8_t *)pass, strlen(pass), salt, sizeof salt, iters, calc, sizeof calc);
    const bool match = ct_equal(calc, hash, sizeof calc);
    secure_zero(calc, sizeof calc);
    return found && match;
}

/** @brief Son giriş zamanını günceller ve kaydeder. */
void userdb_touch_login(const char *name)
{
    const uint32_t now = clock_now();
    user_rec_t *u;

    lock();
    u = find_user(name);
    if (u != NULL && now != 0U) {
        u->last_login = now;
        (void)save_users();
    }
    unlock();
}

/** @brief Kullanıcı listesini kopyalar. */
size_t userdb_list(user_info_t *out, size_t max)
{
    size_t n;

    lock();
    n = s_db.count < max ? s_db.count : max;
    for (size_t i = 0; i < n; i++) {
        to_info(&s_db.users[i], &out[i]);
    }
    unlock();
    return n;
}

/** @brief Tek kullanıcı bilgisi. */
bool userdb_get(const char *name, user_info_t *info)
{
    user_rec_t *u;

    lock();
    u = find_user(name);
    if (u != NULL) {
        to_info(u, info);
    }
    unlock();
    return u != NULL;
}

/** @brief Kullanıcı adı karakter ve uzunluk kontrolü. */
bool userdb_name_valid(const char *name)
{
    const size_t n = strlen(name);

    if (n < 3U || n > USER_NAME_MAX) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        const char c = name[i];
        if (!isalnum((unsigned char)c) && c != '_' && c != '.' && c != '-') {
            return false;
        }
    }
    return true;
}

/** @brief Kullanıcı ekler. */
app_err_t userdb_add(const char *name, const char *pass, const char *role)
{
    uint8_t salt[SALT_LEN], hash[HASH_LEN];
    app_err_t err = check_pass(pass);
    user_rec_t *u;

    if (!userdb_name_valid(name)) {
        return APP_ERR(400, "Geçersiz kullanıcı adı");
    }
    if (role_index(role) < 0) {
        return APP_ERR(400, "Geçersiz rol");
    }
    if (!app_ok(err)) {
        return err;
    }
    hash_password(pass, salt, hash);    /* pahalı işlem kilit dışında */

    lock();
    if (find_user(name) != NULL) {
        err = APP_ERR(409, "Kullanıcı zaten var");
    } else if (s_db.count >= USER_MAX_COUNT) {
        err = APP_ERR(400, "En fazla 8 kullanıcı");
    } else {
        u = &s_db.users[s_db.count++];
        memset(u, 0, sizeof *u);
        strcpy(u->name, name);
        strcpy(u->role, role);
        memcpy(u->salt, salt, sizeof salt);
        memcpy(u->hash, hash, sizeof hash);
        u->iterations = PBKDF2_ITERATIONS;
        err = save_users();
        if (!app_ok(err)) {
            s_db.count--;
        }
    }
    unlock();
    secure_zero(hash, sizeof hash);
    return err;
}

/** @brief Rol değiştirir. */
app_err_t userdb_set_role(const char *name, const char *role)
{
    app_err_t err = APP_OK;
    user_rec_t *u;

    if (role_index(role) < 0) {
        return APP_ERR(400, "Geçersiz rol");
    }
    lock();
    u = find_user(name);
    if (u == NULL) {
        err = APP_ERR(404, "Kullanıcı bulunamadı");
    } else if (strcmp(u->role, "admin") == 0 && strcmp(role, "admin") != 0 && admin_count() == 1U) {
        err = APP_ERR(400, "Son admin'in rolü değiştirilemez");
    } else if (strcmp(u->role, role) != 0) {
        char old[ROLE_NAME_MAX + 1];
        strcpy(old, u->role);
        strcpy(u->role, role);
        err = save_users();
        if (!app_ok(err)) {
            strcpy(u->role, old);
        }
    }
    unlock();
    return err;
}

/** @brief Şifre değiştirir. */
app_err_t userdb_set_pass(const char *name, const char *pass)
{
    uint8_t salt[SALT_LEN], hash[HASH_LEN];
    app_err_t err = check_pass(pass);
    user_rec_t *u;

    if (!app_ok(err)) {
        return err;
    }
    hash_password(pass, salt, hash);
    lock();
    u = find_user(name);
    if (u == NULL) {
        err = APP_ERR(404, "Kullanıcı bulunamadı");
    } else {
        memcpy(u->salt, salt, sizeof salt);
        memcpy(u->hash, hash, sizeof hash);
        u->iterations = PBKDF2_ITERATIONS;
        err = save_users();
    }
    unlock();
    secure_zero(hash, sizeof hash);
    return err;
}

/** @brief Kullanıcı siler. */
app_err_t userdb_delete(const char *name, const char *actor)
{
    app_err_t err = APP_OK;
    user_rec_t *u;

    if (actor != NULL && strcmp(name, actor) == 0) {
        return APP_ERR(400, "Kendini silemezsin");
    }
    lock();
    u = find_user(name);
    if (u == NULL) {
        err = APP_ERR(404, "Kullanıcı bulunamadı");
    } else if (strcmp(u->role, "admin") == 0 && admin_count() == 1U) {
        err = APP_ERR(400, "Son admin silinemez");
    } else {
        const size_t idx = (size_t)(u - s_db.users);
        user_rec_t removed = *u;

        memmove(u, u + 1, (s_db.count - idx - 1U) * sizeof *u);
        s_db.count--;
        err = save_users();
        if (!app_ok(err)) {             /* geri al */
            memmove(&s_db.users[idx + 1U], &s_db.users[idx], (s_db.count - idx) * sizeof *u);
            s_db.users[idx] = removed;
            s_db.count++;
        }
        secure_zero(&removed, sizeof removed);
    }
    unlock();
    return err;
}

/** @brief Rol adı. */
const char *userdb_role_name(unsigned i)
{
    return i < ROLE_COUNT ? k_role_names[i] : "";
}

/** @brief Rol yetkileri. */
perm_mask_t userdb_role_perms(const char *role)
{
    const int r = role_index(role);
    perm_mask_t m = 0;

    if (r >= 0) {
        lock();
        m = s_role_perms[r];
        unlock();
    }
    if ((m & (PERM_SCRIPT_EDIT | PERM_SCRIPT_RUN)) != 0U) {
        m |= PERM_SCRIPT_VIEW;          /* listeyi görmeden yazılamaz/çalıştırılamaz */
    }
    return m;
}

/** @brief Rol yetkilerini günceller ve kaydeder. */
app_err_t userdb_set_role_perms(const perm_mask_t perms[ROLE_COUNT])
{
    perm_mask_t old[ROLE_COUNT];
    app_err_t err;

    lock();
    memcpy(old, s_role_perms, sizeof old);
    memcpy(s_role_perms, perms, sizeof s_role_perms);
    s_role_perms[0] = PERM_ALL;
    err = save_roles();
    if (!app_ok(err)) {
        memcpy(s_role_perms, old, sizeof old);
    }
    unlock();
    return err;
}

/** @brief PBKDF2 süresini çevrim sayacıyla ölçer ve loglar. */
void userdb_benchmark(void)
{
    uint8_t out[HASH_LEN];
    const uint32_t t0 = port_cycles();

    pbkdf2_sha256((const uint8_t *)"benchmark", 9, (const uint8_t *)"salt", 4, 1000, out, sizeof out);
    const uint32_t cycles = port_cycles() - t0;
    const uint32_t us_per_1000 = cycles / (port_cpu_hz() / 1000000U);
    log_printf("userdb: PBKDF2 %u iterasyon ~%lu ms", (unsigned)PBKDF2_ITERATIONS,
               (unsigned long)((uint64_t)us_per_1000 * PBKDF2_ITERATIONS / 1000U / 1000U));
}
