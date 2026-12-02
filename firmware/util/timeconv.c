/**
 * @file    timeconv.c
 * @brief   Howard Hinnant'ın "days_from_civil" algoritmaları (proleptik Gregoryen).
 */
#include "util/timeconv.h"

#include <stdio.h>
#include <string.h>

/**
 * @brief 1970-01-01'den itibaren gün sayısı.
 */
static int32_t days_from_civil(int32_t y, uint32_t m, uint32_t d)
{
    y -= (m <= 2U);
    const int32_t  era = (y >= 0 ? y : y - 399) / 400;
    const uint32_t yoe = (uint32_t)(y - era * 400);
    const uint32_t doy = (153U * (m + (m > 2U ? (uint32_t)-3 : 9U)) + 2U) / 5U + d - 1U;
    const uint32_t doe = yoe * 365U + yoe / 4U - yoe / 100U + doy;

    return era * 146097 + (int32_t)doe - 719468;
}

/**
 * @brief Gün sayısından yıl/ay/gün hesaplar.
 */
static void civil_from_days(int32_t z, civil_time_t *c)
{
    z += 719468;
    const int32_t  era = (z >= 0 ? z : z - 146096) / 146097;
    const uint32_t doe = (uint32_t)(z - era * 146097);
    const uint32_t yoe = (doe - doe / 1460U + doe / 36524U - doe / 146096U) / 365U;
    const int32_t  y   = (int32_t)yoe + era * 400;
    const uint32_t doy = doe - (365U * yoe + yoe / 4U - yoe / 100U);
    const uint32_t mp  = (5U * doy + 2U) / 153U;
    const uint32_t d   = doy - (153U * mp + 2U) / 5U + 1U;
    const uint32_t m   = mp < 10U ? mp + 3U : mp - 9U;

    c->year  = (uint16_t)(y + (m <= 2U));
    c->month = (uint8_t)m;
    c->day   = (uint8_t)d;
}

/** @brief Unix -> takvim. */
void unix_to_civil(uint32_t t, civil_time_t *c)
{
    const int32_t days = (int32_t)(t / 86400U);
    const uint32_t rem = t % 86400U;

    civil_from_days(days, c);
    c->hour = (uint8_t)(rem / 3600U);
    c->min  = (uint8_t)((rem % 3600U) / 60U);
    c->sec  = (uint8_t)(rem % 60U);
    c->wday = (uint8_t)(((days + 3) % 7) + 1);     /* 1970-01-01 Perşembe */
}

/** @brief Takvim -> Unix. */
uint32_t civil_to_unix(const civil_time_t *c)
{
    const int32_t days = days_from_civil(c->year, c->month, c->day);

    return (uint32_t)days * 86400U + (uint32_t)c->hour * 3600U + (uint32_t)c->min * 60U + c->sec;
}

/** @brief Yerel saatle "YYYY-MM-DD HH:MM". */
void format_datetime(uint32_t t, int32_t tz_min, char *buf, size_t cap)
{
    civil_time_t c;

    if (t == 0U) {
        snprintf(buf, cap, "\xE2\x80\x93");     /* "–" */
        return;
    }
    unix_to_civil((uint32_t)((int64_t)t + (int64_t)tz_min * 60), &c);
    snprintf(buf, cap, "%04u-%02u-%02u %02u:%02u", c.year, c.month, c.day, c.hour, c.min);
}
