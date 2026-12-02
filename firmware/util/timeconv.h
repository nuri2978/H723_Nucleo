/**
 * @file    timeconv.h
 * @brief   Unix zamanı <-> takvim dönüşümü (saat dilimi ofsetli).
 */
#ifndef TIMECONV_H
#define TIMECONV_H

#include <stddef.h>
#include <stdint.h>

/** @brief Takvim bileşenleri. */
typedef struct {
    uint16_t year;
    uint8_t  month;     /* 1-12 */
    uint8_t  day;       /* 1-31 */
    uint8_t  hour, min, sec;
    uint8_t  wday;      /* 1 = Pazartesi ... 7 = Pazar */
} civil_time_t;

/** @brief Unix saniyesini takvim zamanına çevirir. */
void unix_to_civil(uint32_t t, civil_time_t *c);

/** @brief Takvim zamanını Unix saniyesine çevirir. */
uint32_t civil_to_unix(const civil_time_t *c);

/**
 * @brief "YYYY-MM-DD HH:MM" biçiminde yazar. t == 0 ise "–".
 * @param tz_min UTC'ye eklenecek dakika
 */
void format_datetime(uint32_t t, int32_t tz_min, char *buf, size_t cap);

#endif /* TIMECONV_H */
