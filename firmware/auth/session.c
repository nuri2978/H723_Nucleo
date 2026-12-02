/**
 * @file    session.c
 * @brief   Sabit boyutlu oturum tablosu.
 */
#include "auth/session.h"

#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#include "drivers/rng.h"
#include "util/sha256.h"

/** @brief Tablodaki tek oturum. */
typedef struct {
    bool           used;
    TickType_t     last;
    session_info_t info;
} session_t;

static session_t         s_sessions[SESSION_MAX];
static SemaphoreHandle_t s_mutex;

/** @brief Oturumun zaman aşımına uğrayıp uğramadığını kontrol eder. */
static bool expired(const session_t *s, TickType_t now)
{
    return (now - s->last) > pdMS_TO_TICKS(SESSION_TIMEOUT_S * 1000U);
}

/** @brief 16 rastgele baytı 32 karakter hex token'a çevirir. */
static void make_token(char out[SESSION_TOKEN_LEN + 1])
{
    static const char hex[] = "0123456789abcdef";
    uint8_t raw[SESSION_TOKEN_LEN / 2];

    rng_fill(raw, sizeof raw);
    for (size_t i = 0; i < sizeof raw; i++) {
        out[2 * i]     = hex[raw[i] >> 4];
        out[2 * i + 1] = hex[raw[i] & 0x0FU];
    }
    out[SESSION_TOKEN_LEN] = '\0';
    secure_zero(raw, sizeof raw);
}

/** @brief Token'ı sabit zamanlı karşılaştırır. */
static bool token_match(const session_t *s, const char *token)
{
    return strlen(token) == SESSION_TOKEN_LEN && ct_equal(s->info.token, token, SESSION_TOKEN_LEN);
}

/** @brief Mutex'i oluşturur. */
void session_init(void)
{
    s_mutex = xSemaphoreCreateMutex();
}

/** @brief Yeni oturum açar. */
void session_create(const char *user, const char *role, perm_mask_t perms, session_info_t *out)
{
    const TickType_t now = xTaskGetTickCount();
    session_t *slot = NULL;

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    for (int i = 0; i < SESSION_MAX; i++) {
        session_t *s = &s_sessions[i];
        if (!s->used || expired(s, now)) {
            slot = s;
            break;
        }
        if (slot == NULL || (now - s->last) > (now - slot->last)) {
            slot = s;           /* en uzun süredir kullanılmayan */
        }
    }
    memset(slot, 0, sizeof *slot);
    slot->used = true;
    slot->last = now;
    make_token(slot->info.token);
    strncpy(slot->info.user, user, USER_NAME_MAX);
    strncpy(slot->info.role, role, ROLE_NAME_MAX);
    slot->info.perms = perms;
    *out = slot->info;
    xSemaphoreGive(s_mutex);
}

/** @brief Token'ı doğrular. */
bool session_lookup(const char *token, session_info_t *out)
{
    const TickType_t now = xTaskGetTickCount();
    bool ok = false;

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    for (int i = 0; i < SESSION_MAX; i++) {
        session_t *s = &s_sessions[i];
        if (!s->used || !token_match(s, token)) {
            continue;
        }
        if (expired(s, now)) {
            s->used = false;
            break;
        }
        s->last = now;
        *out = s->info;
        ok = true;
        break;
    }
    xSemaphoreGive(s_mutex);
    return ok;
}

/** @brief Oturumu kapatır. */
void session_remove(const char *token)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    for (int i = 0; i < SESSION_MAX; i++) {
        if (s_sessions[i].used && token_match(&s_sessions[i], token)) {
            memset(&s_sessions[i], 0, sizeof s_sessions[i]);
        }
    }
    xSemaphoreGive(s_mutex);
}

/** @brief Bir kullanıcının oturumlarını kapatır. */
void session_remove_user(const char *user, const char *except_token)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    for (int i = 0; i < SESSION_MAX; i++) {
        session_t *s = &s_sessions[i];
        if (s->used && strcmp(s->info.user, user) == 0 &&
            (except_token == NULL || !token_match(s, except_token))) {
            memset(s, 0, sizeof *s);
        }
    }
    xSemaphoreGive(s_mutex);
}
