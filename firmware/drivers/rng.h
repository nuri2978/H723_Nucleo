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

#endif /* RNG_H */
