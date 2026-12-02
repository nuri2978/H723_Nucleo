/**
 * @file    sha256.h
 * @brief   Yazılım SHA-256, HMAC-SHA256 ve PBKDF2-HMAC-SHA256 (donanım HASH periferine bağımlı değil).
 */
#ifndef SHA256_H
#define SHA256_H

#include <stddef.h>
#include <stdint.h>

#define SHA256_BLOCK_SIZE  64U
#define SHA256_DIGEST_SIZE 32U

typedef struct {
    uint32_t state[8];
    uint64_t total;
    uint8_t  buf[SHA256_BLOCK_SIZE];
    size_t   buf_len;
} sha256_ctx_t;

/** @brief Bağlamı başlangıç değerlerine getirir. */
void sha256_init(sha256_ctx_t *c);
/** @brief Veriyi özete ekler. */
void sha256_update(sha256_ctx_t *c, const void *data, size_t len);
/** @brief Özeti tamamlar ve 32 bayt çıktı yazar. */
void sha256_final(sha256_ctx_t *c, uint8_t out[SHA256_DIGEST_SIZE]);
/** @brief Tek çağrıda SHA-256. */
void sha256(const void *data, size_t len, uint8_t out[SHA256_DIGEST_SIZE]);

/** @brief HMAC-SHA256. */
void hmac_sha256(const uint8_t *key, size_t key_len, const void *msg, size_t msg_len,
                 uint8_t out[SHA256_DIGEST_SIZE]);

/**
 * @brief PBKDF2-HMAC-SHA256 (RFC 8018). HMAC iç/dış durumları bir kez
 *        hesaplanır; her iterasyon iki sıkıştırma fonksiyonu çağrısıdır.
 */
void pbkdf2_sha256(const uint8_t *pass, size_t pass_len, const uint8_t *salt, size_t salt_len,
                   uint32_t iterations, uint8_t *out, size_t out_len);

/**
 * @brief Sabit zamanlı karşılaştırma (zamanlama saldırılarına karşı).
 * @return Eşitse 1
 */
int ct_equal(const void *a, const void *b, size_t len);

/** @brief Hassas veriyi derleyicinin silemeyeceği şekilde sıfırlar. */
void secure_zero(void *p, size_t len);

#endif /* SHA256_H */
