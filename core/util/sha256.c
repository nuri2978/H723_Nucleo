/**
 * @file    sha256.c
 * @brief   FIPS 180-4 SHA-256, RFC 2104 HMAC, RFC 8018 PBKDF2.
 */
#include "util/sha256.h"

#include <string.h>

static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

/** @brief 32 bit sağa döndürme. */
static inline uint32_t ror(uint32_t x, unsigned n)
{
    return (x >> n) | (x << (32U - n));
}

/** @brief Big-endian 32 bit okuma. */
static inline uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

/** @brief Big-endian 32 bit yazma. */
static inline void put_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/**
 * @brief Tek bir 64 baytlık bloğu sıkıştırır.
 */
static void compress(uint32_t st[8], const uint8_t blk[64])
{
    uint32_t w[64];
    uint32_t a = st[0], b = st[1], c = st[2], d = st[3];
    uint32_t e = st[4], f = st[5], g = st[6], h = st[7];

    for (int i = 0; i < 16; i++) {
        w[i] = be32(blk + 4 * i);
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    for (int i = 0; i < 64; i++) {
        uint32_t t1 = h + (ror(e, 6) ^ ror(e, 11) ^ ror(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
        uint32_t t2 = (ror(a, 2) ^ ror(a, 13) ^ ror(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    st[0] += a; st[1] += b; st[2] += c; st[3] += d;
    st[4] += e; st[5] += f; st[6] += g; st[7] += h;
}

/** @brief SHA-256 başlangıç durumu. */
void sha256_init(sha256_ctx_t *c)
{
    static const uint32_t iv[8] = {
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19
    };

    memcpy(c->state, iv, sizeof iv);
    c->total = 0;
    c->buf_len = 0;
}

/** @brief Veriyi bloklara bölerek işler. */
void sha256_update(sha256_ctx_t *c, const void *data, size_t len)
{
    const uint8_t *p = data;

    c->total += len;
    while (len > 0U) {
        size_t n = SHA256_BLOCK_SIZE - c->buf_len;
        if (n > len) {
            n = len;
        }
        memcpy(c->buf + c->buf_len, p, n);
        c->buf_len += n;
        p += n;
        len -= n;
        if (c->buf_len == SHA256_BLOCK_SIZE) {
            compress(c->state, c->buf);
            c->buf_len = 0;
        }
    }
}

/** @brief Dolgu ve uzunluk ekleyip özeti çıkarır. */
void sha256_final(sha256_ctx_t *c, uint8_t out[SHA256_DIGEST_SIZE])
{
    const uint64_t bits = c->total * 8U;
    uint8_t pad = 0x80;
    uint8_t lenbuf[8];

    sha256_update(c, &pad, 1);
    pad = 0;
    while (c->buf_len != 56U) {
        sha256_update(c, &pad, 1);
    }
    for (int i = 0; i < 8; i++) {
        lenbuf[i] = (uint8_t)(bits >> (56 - 8 * i));
    }
    sha256_update(c, lenbuf, 8);
    for (int i = 0; i < 8; i++) {
        put_be32(out + 4 * i, c->state[i]);
    }
}

/** @brief Tek çağrıda özet. */
void sha256(const void *data, size_t len, uint8_t out[SHA256_DIGEST_SIZE])
{
    sha256_ctx_t c;

    sha256_init(&c);
    sha256_update(&c, data, len);
    sha256_final(&c, out);
}

/**
 * @brief HMAC iç ve dış bağlamlarını anahtarla hazırlar.
 */
static void hmac_prepare(const uint8_t *key, size_t key_len, sha256_ctx_t *inner, sha256_ctx_t *outer)
{
    uint8_t k[SHA256_BLOCK_SIZE] = {0};
    uint8_t pad[SHA256_BLOCK_SIZE];

    if (key_len > SHA256_BLOCK_SIZE) {
        sha256(key, key_len, k);
    } else {
        memcpy(k, key, key_len);
    }
    for (size_t i = 0; i < SHA256_BLOCK_SIZE; i++) {
        pad[i] = k[i] ^ 0x36U;
    }
    sha256_init(inner);
    sha256_update(inner, pad, sizeof pad);
    for (size_t i = 0; i < SHA256_BLOCK_SIZE; i++) {
        pad[i] = k[i] ^ 0x5cU;
    }
    sha256_init(outer);
    sha256_update(outer, pad, sizeof pad);
    secure_zero(k, sizeof k);
    secure_zero(pad, sizeof pad);
}

/** @brief Hazır bağlamlarla HMAC hesaplar (bağlamlar kopyalanır). */
static void hmac_run(const sha256_ctx_t *inner, const sha256_ctx_t *outer,
                     const void *msg, size_t msg_len, uint8_t out[SHA256_DIGEST_SIZE])
{
    sha256_ctx_t c = *inner;
    uint8_t ih[SHA256_DIGEST_SIZE];

    sha256_update(&c, msg, msg_len);
    sha256_final(&c, ih);
    c = *outer;
    sha256_update(&c, ih, sizeof ih);
    sha256_final(&c, out);
}

/** @brief HMAC-SHA256. */
void hmac_sha256(const uint8_t *key, size_t key_len, const void *msg, size_t msg_len,
                 uint8_t out[SHA256_DIGEST_SIZE])
{
    sha256_ctx_t inner, outer;

    hmac_prepare(key, key_len, &inner, &outer);
    hmac_run(&inner, &outer, msg, msg_len, out);
}

/**
 * @brief 32 baytlık mesajın HMAC'i: dolgu önceden bilindiği için
 *        sha256_update yerine doğrudan sıkıştırma kullanılır (hızlı yol).
 */
static void hmac32_fast(const sha256_ctx_t *inner, const sha256_ctx_t *outer,
                        const uint8_t in[32], uint8_t out[32])
{
    uint8_t blk[64];
    uint32_t st[8];

    /* blok: 32 bayt mesaj | 0x80 | sıfırlar | uzunluk = (64+32)*8 = 768 bit */
    memcpy(blk, in, 32);
    memset(blk + 32, 0, 32);
    blk[32] = 0x80;
    blk[62] = 0x03;
    blk[63] = 0x00;

    memcpy(st, inner->state, sizeof st);
    compress(st, blk);
    for (int i = 0; i < 8; i++) {
        put_be32(blk + 4 * i, st[i]);
    }
    memcpy(st, outer->state, sizeof st);
    compress(st, blk);
    for (int i = 0; i < 8; i++) {
        put_be32(out + 4 * i, st[i]);
    }
}

/** @brief PBKDF2-HMAC-SHA256. */
void pbkdf2_sha256(const uint8_t *pass, size_t pass_len, const uint8_t *salt, size_t salt_len,
                   uint32_t iterations, uint8_t *out, size_t out_len)
{
    sha256_ctx_t inner, outer, c;
    uint8_t u[SHA256_DIGEST_SIZE], t[SHA256_DIGEST_SIZE], idx[4];
    uint32_t block = 1;

    hmac_prepare(pass, pass_len, &inner, &outer);
    while (out_len > 0U) {
        size_t n = out_len < SHA256_DIGEST_SIZE ? out_len : SHA256_DIGEST_SIZE;

        /* U1 = HMAC(P, S || INT(i)) */
        put_be32(idx, block);
        c = inner;
        sha256_update(&c, salt, salt_len);
        sha256_update(&c, idx, 4);
        sha256_final(&c, u);
        c = outer;
        sha256_update(&c, u, sizeof u);
        sha256_final(&c, u);
        memcpy(t, u, sizeof t);

        for (uint32_t i = 1; i < iterations; i++) {
            hmac32_fast(&inner, &outer, u, u);
            for (size_t j = 0; j < sizeof t; j++) {
                t[j] ^= u[j];
            }
        }
        memcpy(out, t, n);
        out += n;
        out_len -= n;
        block++;
    }
    secure_zero(&inner, sizeof inner);
    secure_zero(&outer, sizeof outer);
    secure_zero(u, sizeof u);
    secure_zero(t, sizeof t);
}

/** @brief Sabit zamanlı eşitlik. */
int ct_equal(const void *a, const void *b, size_t len)
{
    const volatile uint8_t *x = a;
    const volatile uint8_t *y = b;
    uint8_t diff = 0;

    for (size_t i = 0; i < len; i++) {
        diff |= (uint8_t)(x[i] ^ y[i]);
    }
    return diff == 0U;
}

/** @brief volatile işaretçiyle sıfırlama (optimize edilmez). */
void secure_zero(void *p, size_t len)
{
    volatile uint8_t *v = p;

    while (len-- > 0U) {
        *v++ = 0;
    }
}
