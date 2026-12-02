/**
 * @file    rng.h
 * @brief   Donanım rastgele sayı üreteci (RNG, HSI48 kaynaklı).
 */
#ifndef RNG_H
#define RNG_H

#include <stddef.h>
#include <stdint.h>

/** @brief RNG periferini başlatır. */
void rng_init(void);

/** @brief 32 bit gerçek rastgele sayı döndürür (task güvenli). */
uint32_t rng_u32(void);

/** @brief Verilen buffer'ı rastgele baytlarla doldurur. */
void rng_fill(void *buf, size_t len);

/** @brief Teşhis sayaçları. */
typedef struct {
    uint32_t calls;         /* rng_u32 çağrı sayısı */
    uint32_t recoveries;    /* seed hatası kurtarma sayısı */
    uint32_t resets;        /* kurtarmanın zaman aşımına uğradığı sayı */
    uint32_t fallbacks;     /* RNG kullanılamadığı için yedek üreteçle verilen değer */
    uint32_t sr;            /* RNG_SR anlık değeri */
} rng_stats_t;

/** @brief Teşhis sayaçlarını doldurur. */
void rng_stats(rng_stats_t *st);

#endif /* RNG_H */
