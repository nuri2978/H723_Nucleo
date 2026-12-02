/**
 * @file    ratelimit.h
 * @brief   Kaynak (IP) başına giriş denemesi sınırlama.
 *
 * Art arda 5 hatalı denemeden sonra bekleme süresi 5 sn'den başlayıp her
 * hatada ikiye katlanır (en fazla 15 dk). Başarılı giriş sayacı sıfırlar.
 */
#ifndef RATELIMIT_H
#define RATELIMIT_H

#include <stdint.h>

#define RATELIMIT_FREE_TRIES   5U

/**
 * @brief Kaynağın şu an kilitli olup olmadığını sorgular.
 * @param key IP adresi (UART konsolu için sabit bir anahtar)
 * @return Kalan bekleme süresi (sn), 0 = deneme yapılabilir
 */
uint32_t ratelimit_check(uint32_t key);

/** @brief Hatalı denemeyi kaydeder. */
void ratelimit_fail(uint32_t key);

/** @brief Başarılı girişte kaydı temizler. */
void ratelimit_success(uint32_t key);

#endif /* RATELIMIT_H */
