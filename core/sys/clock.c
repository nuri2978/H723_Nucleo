/**
 * @file    clock.c
 * @brief   Gerçek zaman saati: port RTC'si (yoksa yazılım saati).
 */
#include "sys/clock.h"

#include "FreeRTOS.h"
#include "task.h"

#include "port.h"
#include "sys/log.h"
#include "util/timeconv.h"

#define CLOCK_MIN_VALID   1735689600UL      /* 2025-01-01: altındaki değerler geçersiz */

static bool              s_has_rtc;
static volatile uint32_t s_soft_base;       /* RTC yoksa: tick 0 anındaki unix zamanı */

/**
 * @brief RTC'yi başlatır; yoksa yazılım saati kullanılır.
 */
void clock_init(void)
{
    s_has_rtc = port_rtc_init();
    if (!s_has_rtc) {
        log_printf("clock: RTC yok, yazılım saati kullanılacak");
    }
}

/** @brief Unix zamanını döndürür; geçersizse 0. */
uint32_t clock_now(void)
{
    uint32_t t;

    if (s_has_rtc) {
        taskENTER_CRITICAL();
        t = port_rtc_get();
        taskEXIT_CRITICAL();
    } else {
        t = (s_soft_base == 0U) ? 0U : s_soft_base + xTaskGetTickCount() / configTICK_RATE_HZ;
    }
    return (t >= CLOCK_MIN_VALID) ? t : 0U;
}

/** @brief Saatin geçerli olup olmadığını döndürür. */
bool clock_valid(void)
{
    return clock_now() != 0U;
}

/** @brief RTC'yi (veya yazılım saatini) ayarlar. */
void clock_set(uint32_t unix_time)
{
    if (!s_has_rtc) {
        s_soft_base = unix_time - xTaskGetTickCount() / configTICK_RATE_HZ;
        return;
    }
    taskENTER_CRITICAL();
    port_rtc_set(unix_time);
    taskEXIT_CRITICAL();
}

/** @brief Yerel saatle biçimlendirir. */
void clock_format(uint32_t unix_time, char *buf, size_t cap)
{
    format_datetime(unix_time, CLOCK_TZ_OFFSET_MIN, buf, cap);
}
