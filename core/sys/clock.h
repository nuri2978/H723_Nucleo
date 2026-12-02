/**
 * @file    clock.h
 * @brief   Gerçek zaman saati: port RTC'si (yoksa yazılım saati).
 *
 * RTC yedek domain'de durduğu için reset sonrası saat korunur. LSE yoksa
 * yazılım saati (tick + ofset) kullanılır; ayarlanana kadar zaman "geçersiz"dir.
 */
#ifndef CLOCK_H
#define CLOCK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Saat dilimi ofseti (dakika). Varsayılan Türkiye: UTC+3. */
#ifndef CLOCK_TZ_OFFSET_MIN
#define CLOCK_TZ_OFFSET_MIN 180
#endif

/** @brief RTC'yi başlatır. Zamanlayıcıdan önce çağrılabilir. */
void clock_init(void);

/** @brief Saat geçerli mi (ayarlanmış ya da RTC önceki açılıştan ayarlı)? */
bool clock_valid(void);

/** @brief Unix zamanı (UTC). Geçersizse 0. */
uint32_t clock_now(void);

/** @brief Unix zamanını ayarlar. */
void clock_set(uint32_t unix_time);

/** @brief Unix zamanını yerel "YYYY-MM-DD HH:MM" olarak biçimlendirir; 0 -> "–". */
void clock_format(uint32_t unix_time, char *buf, size_t cap);

#endif /* CLOCK_H */
