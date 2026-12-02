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

/**
 * @brief Teşhis sayaçları.
 * @param[out] calls    rng_u32 çağrı sayısı
 * @param[out] restarts Seed/clock hatası nedeniyle yeniden başlatma sayısı
 * @param[out] sr       RNG_SR anlık değeri
 */
void rng_stats(uint32_t *calls, uint32_t *restarts, uint32_t *sr);

#endif /* RNG_H */
