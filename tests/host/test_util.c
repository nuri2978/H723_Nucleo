/**
 * @file    test_util.c
 * @brief   json_writer ve fmt birim testleri.
 */
#include "test_main.h"
#include "util/fmt.h"
#include "util/json_writer.h"

static char   g_out[512];
static size_t g_len;

/** @brief Test sink'i: çıktıyı global buffer'a ekler. */
static void sink(void *ctx, const char *d, size_t n)
{
    (void)ctx;
    memcpy(g_out + g_len, d, n);
    g_len += n;
    g_out[g_len] = '\0';
}

/** @brief İç içe nesne/dizi, virgül ve kaçış kontrolü. */
static void test_json(void)
{
    json_writer_t w;

    g_len = 0;
    jw_init(&w, sink, NULL);
    jw_obj_begin(&w);
    jw_kv_int(&w, "a", -5);
    jw_kv_fixed(&w, "cpu", 183, 1);
    jw_kv_fixed(&w, "v", 3298, 3);
    jw_kv_fixed(&w, "n", -7, 1);
    jw_key(&w, "arr");
    jw_arr_begin(&w);
    jw_int(&w, 1);
    jw_obj_begin(&w);
    jw_obj_end(&w);
    jw_null(&w);
    jw_arr_end(&w);
    jw_kv_str(&w, "s", "q\"\\\n\x01ş");
    jw_kv_bool(&w, "b", false);
    jw_obj_end(&w);
    CHECK_STR(g_out, "{\"a\":-5,\"cpu\":18.3,\"v\":3.298,\"n\":-0.7,\"arr\":[1,{},null],"
                     "\"s\":\"q\\\"\\\\\\n\\u0001ş\",\"b\":false}");
}

/** @brief IP/MAC biçimlendirme ve katı IP ayrıştırma. */
static void test_fmt(void)
{
    char buf[20];
    uint32_t ip;
    const uint8_t mac[6] = { 0x00, 0x80, 0xE1, 0x2A, 0x4F, 0x10 };

    CHECK(fmt_parse_ip("192.168.1.50", &ip));
    fmt_ip(ip, buf, sizeof buf);
    CHECK_STR(buf, "192.168.1.50");
    CHECK(!fmt_parse_ip("192.168.1", &ip));
    CHECK(!fmt_parse_ip("192.168.1.256", &ip));
    CHECK(!fmt_parse_ip("1.2.3.4 ", &ip));
    CHECK(!fmt_parse_ip("1..3.4", &ip));
    CHECK(!fmt_parse_ip("0001.2.3.4", &ip));
    fmt_mac(mac, buf, sizeof buf);
    CHECK_STR(buf, "00:80:E1:2A:4F:10");
}

/** @brief Test giriş noktası. */
int main(void)
{
    test_json();
    test_fmt();
    return TEST_RESULT();
}
