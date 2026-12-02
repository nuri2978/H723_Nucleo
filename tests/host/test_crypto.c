/**
 * @file    test_crypto.c
 * @brief   SHA-256 / HMAC / PBKDF2 test vektörleri (FIPS 180-2, RFC 4231, RFC 7914).
 */
#include "test_main.h"
#include "util/sha256.h"

/** @brief Baytları hex metne çevirir. */
static const char *hex(const uint8_t *b, size_t n)
{
    static char s[256];
    for (size_t i = 0; i < n; i++) {
        sprintf(s + 2 * i, "%02x", b[i]);
    }
    return s;
}

/** @brief SHA-256 bilinen özetler. */
static void test_sha(void)
{
    uint8_t d[32];

    sha256("abc", 3, d);
    CHECK_STR(hex(d, 32), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    sha256("", 0, d);
    CHECK_STR(hex(d, 32), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, d);
    CHECK_STR(hex(d, 32), "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
}

/** @brief RFC 4231 test 2. */
static void test_hmac(void)
{
    uint8_t d[32];

    hmac_sha256((const uint8_t *)"Jefe", 4, "what do ya want for nothing?", 28, d);
    CHECK_STR(hex(d, 32), "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
}

/** @brief PBKDF2-HMAC-SHA256 vektörleri (RFC 7914 §11 ve yaygın referans). */
static void test_pbkdf2(void)
{
    uint8_t d[64];

    pbkdf2_sha256((const uint8_t *)"passwd", 6, (const uint8_t *)"salt", 4, 1, d, 64);
    CHECK_STR(hex(d, 64), "55ac046e56e3089fec1691c22544b605f94185216dde0465e68b9d57c20dacbc"
                          "49ca9cccf179b645991664b39d77ef317c71b845b1e30bd509112041d3a19783");
    pbkdf2_sha256((const uint8_t *)"Password", 8, (const uint8_t *)"NaCl", 4, 80000, d, 64);
    CHECK_STR(hex(d, 64), "4ddcd8f60b98be21830cee5ef22701f9641a4418d04c0414aeff08876b34ab56"
                          "a1d425a1225833549adb841b51c9b3176a272bdebba1d078478f62b397f33c8d");
    pbkdf2_sha256((const uint8_t *)"password", 8, (const uint8_t *)"salt", 4, 4096, d, 32);
    CHECK_STR(hex(d, 32), "c5e478d59288c841aa530db6845c4c8d962893a001ce4e11a4963873aa98134a");
}

/** @brief Sabit zamanlı karşılaştırma. */
static void test_ct(void)
{
    CHECK(ct_equal("abcd", "abcd", 4));
    CHECK(!ct_equal("abcd", "abce", 4));
}

/** @brief Test giriş noktası. */
int main(void)
{
    test_sha();
    test_hmac();
    test_pbkdf2();
    test_ct();
    return TEST_RESULT();
}
