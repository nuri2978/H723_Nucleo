/**
 * @file    clock.c
 * @brief   RTC + SNTP.
 */
#include "sys/clock.h"

#include "FreeRTOS.h"
#include "task.h"
#include "stm32h7xx_hal.h"

#if !H723_UART_ONLY
#include "lwip/apps/sntp.h"
#include "lwip/ip4_addr.h"
#include "lwip/tcpip.h"
#endif

#include "sys/log.h"
#include "util/timeconv.h"

#define CLOCK_MIN_VALID   1735689600UL      /* 2025-01-01: altındaki değerler geçersiz */

static RTC_HandleTypeDef s_rtc;
static bool              s_has_rtc;
static volatile uint32_t s_soft_base;       /* RTC yoksa: tick 0 anındaki unix zamanı */

/**
 * @brief RTC'yi LSE ile başlatır. Takvim zaten ayarlıysa dokunmaz.
 */
void clock_init(void)
{
    RCC_PeriphCLKInitTypeDef pclk = {0};

    if (!__HAL_RCC_GET_FLAG(RCC_FLAG_LSERDY)) {
        log_printf("clock: LSE yok, yazılım saati kullanılacak");
        return;
    }
    HAL_PWR_EnableBkUpAccess();
    pclk.PeriphClockSelection = RCC_PERIPHCLK_RTC;
    pclk.RTCClockSelection    = RCC_RTCCLKSOURCE_LSE;
    if (HAL_RCCEx_PeriphCLKConfig(&pclk) != HAL_OK) {
        return;
    }
    __HAL_RCC_RTC_ENABLE();

    s_rtc.Instance            = RTC;
    s_rtc.Init.HourFormat     = RTC_HOURFORMAT_24;
    s_rtc.Init.AsynchPrediv   = 127;
    s_rtc.Init.SynchPrediv    = 255;
    s_rtc.Init.OutPut         = RTC_OUTPUT_DISABLE;
    s_rtc.Init.OutPutPolarity = RTC_OUTPUT_POLARITY_HIGH;
    s_rtc.Init.OutPutType     = RTC_OUTPUT_TYPE_OPENDRAIN;
    s_rtc.Init.OutPutRemap    = RTC_OUTPUT_REMAP_NONE;

    if ((RTC->ISR & RTC_ISR_INITS) != 0U) {
        s_rtc.State = HAL_RTC_STATE_READY;    /* takvim korunuyor: yeniden init etme */
        s_has_rtc = true;
    } else {
        s_has_rtc = (HAL_RTC_Init(&s_rtc) == HAL_OK);
    }
}

/**
 * @brief RTC'den UTC unix zamanını okur (GetTime + GetDate sırası zorunlu).
 */
static uint32_t rtc_read(void)
{
    RTC_TimeTypeDef t;
    RTC_DateTypeDef d;
    civil_time_t c;

    HAL_RTC_GetTime(&s_rtc, &t, RTC_FORMAT_BIN);
    HAL_RTC_GetDate(&s_rtc, &d, RTC_FORMAT_BIN);
    c.year  = (uint16_t)(2000U + d.Year);
    c.month = d.Month;
    c.day   = d.Date;
    c.hour  = t.Hours;
    c.min   = t.Minutes;
    c.sec   = t.Seconds;
    return civil_to_unix(&c);
}

/** @brief Unix zamanını döndürür; geçersizse 0. */
uint32_t clock_now(void)
{
    uint32_t t;

    if (s_has_rtc) {
        taskENTER_CRITICAL();
        t = rtc_read();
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
    civil_time_t c;
    RTC_TimeTypeDef t = {0};
    RTC_DateTypeDef d = {0};

    if (!s_has_rtc) {
        s_soft_base = unix_time - xTaskGetTickCount() / configTICK_RATE_HZ;
        return;
    }
    unix_to_civil(unix_time, &c);
    t.Hours   = c.hour;
    t.Minutes = c.min;
    t.Seconds = c.sec;
    d.Year    = (uint8_t)(c.year - 2000U);
    d.Month   = c.month;
    d.Date    = c.day;
    d.WeekDay = c.wday;
    taskENTER_CRITICAL();
    HAL_RTC_SetTime(&s_rtc, &t, RTC_FORMAT_BIN);
    HAL_RTC_SetDate(&s_rtc, &d, RTC_FORMAT_BIN);
    taskEXIT_CRITICAL();
}

/** @brief Yerel saatle biçimlendirir. */
void clock_format(uint32_t unix_time, char *buf, size_t cap)
{
    format_datetime(unix_time, CLOCK_TZ_OFFSET_MIN, buf, cap);
}

#if !H723_UART_ONLY
/**
 * @brief lwIP SNTP_SET_SYSTEM_TIME kancası (tcpip_thread bağlamında).
 */
void sntp_time_set_cb(unsigned long sec)
{
    const bool first = !clock_valid();

    clock_set((uint32_t)sec);
    if (first) {
        char buf[20];
        clock_format((uint32_t)sec, buf, sizeof buf);
        log_printf("clock: SNTP ile ayarlandı: %s", buf);
    }
}

/**
 * @brief SNTP'yi pool.ntp.org ve ağ geçidi sunucularıyla başlatır.
 */
void clock_start_sntp(uint32_t gw_ip_net)
{
    ip_addr_t gw;

    LOCK_TCPIP_CORE();
    if (sntp_enabled()) {
        sntp_stop();
    }
    sntp_setoperatingmode(SNTP_OPMODE_POLL);
    sntp_setservername(0, "pool.ntp.org");
    ip_addr_set_ip4_u32(&gw, gw_ip_net);
    sntp_setserver(1, &gw);
    sntp_init();
    UNLOCK_TCPIP_CORE();
}
#endif /* !H723_UART_ONLY */
