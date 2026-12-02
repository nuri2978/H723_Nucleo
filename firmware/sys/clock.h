/**
 * @file    clock.h
 * @brief   Gerçek zaman saati: LSE'li RTC + SNTP senkronizasyonu.
 *
 * RTC yedek domain'de durduğu için reset sonrası saat korunur. LSE yoksa
 * yazılım saati (tick + ofset) kullanılır; SNTP gelene kadar zaman "geçersiz"dir.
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

/** @brief SNTP istemcisini başlatır (net hazır olduktan sonra). */
void clock_start_sntp(uint32_t gw_ip_net);

/** @brief Saat geçerli mi (SNTP ile ya da önceki açılıştan ayarlı)? */
bool clock_valid(void);

/** @brief Unix zamanı (UTC). Geçersizse 0. */
uint32_t clock_now(void);

/** @brief Unix zamanını ayarlar. */
void clock_set(uint32_t unix_time);

/** @brief Unix zamanını yerel "YYYY-MM-DD HH:MM" olarak biçimlendirir; 0 -> "–". */
void clock_format(uint32_t unix_time, char *buf, size_t cap);

#endif /* CLOCK_H */
