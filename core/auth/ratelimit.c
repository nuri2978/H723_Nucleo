/**
 * @file    ratelimit.c
 * @brief   Küçük LRU tablo ile artan bekleme süresi.
 */
#include "auth/ratelimit.h"

#include <stdbool.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#define RATELIMIT_SLOTS     8
#define RATELIMIT_BASE_S    5U
#define RATELIMIT_MAX_S     (15U * 60U)

/** @brief Tek kaynak kaydı. */
typedef struct {
    uint32_t   key;
    uint32_t   fails;
    TickType_t until;       /* kilidin bittiği tick */
    TickType_t touched;
    bool       used;
} rl_entry_t;

static rl_entry_t s_tab[RATELIMIT_SLOTS];

/** @brief Kaydı bulur; create ise yoksa en eskisinin yerine açar. */
static rl_entry_t *lookup(uint32_t key, bool create)
{
    rl_entry_t *oldest = &s_tab[0];

    for (int i = 0; i < RATELIMIT_SLOTS; i++) {
        if (s_tab[i].used && s_tab[i].key == key) {
            return &s_tab[i];
        }
        if (!s_tab[i].used) {
            oldest = &s_tab[i];
        } else if (oldest->used && s_tab[i].touched < oldest->touched) {
            oldest = &s_tab[i];
        }
    }
    if (!create) {
        return NULL;
    }
    memset(oldest, 0, sizeof *oldest);
    oldest->used = true;
    oldest->key  = key;
    return oldest;
}

/** @brief Kalan kilit süresini döndürür. */
uint32_t ratelimit_check(uint32_t key)
{
    const TickType_t now = xTaskGetTickCount();
    uint32_t left = 0;
    rl_entry_t *e;

    taskENTER_CRITICAL();
    e = lookup(key, false);
    if (e != NULL && (int32_t)(e->until - now) > 0) {
        left = (e->until - now) / configTICK_RATE_HZ + 1U;
    }
    taskEXIT_CRITICAL();
    return left;
}

/** @brief Hatalı denemeyi sayar; eşik aşıldıysa kilitler. */
void ratelimit_fail(uint32_t key)
{
    const TickType_t now = xTaskGetTickCount();
    rl_entry_t *e;

    taskENTER_CRITICAL();
    e = lookup(key, true);
    e->fails++;
    e->touched = now;
    if (e->fails >= RATELIMIT_FREE_TRIES) {
        const uint32_t step = e->fails - RATELIMIT_FREE_TRIES;
        uint32_t wait = (step < 8U) ? (RATELIMIT_BASE_S << step) : RATELIMIT_MAX_S;
        if (wait > RATELIMIT_MAX_S) {
            wait = RATELIMIT_MAX_S;
        }
        e->until = now + pdMS_TO_TICKS(wait * 1000U);
    }
    taskEXIT_CRITICAL();
}

/** @brief Başarılı girişte kaydı siler. */
void ratelimit_success(uint32_t key)
{
    rl_entry_t *e;

    taskENTER_CRITICAL();
    e = lookup(key, false);
    if (e != NULL) {
        e->used = false;
    }
    taskEXIT_CRITICAL();
}
