/**
 * @file    test_util.c
 * @brief   json_writer ve fmt birim testleri.
 */
#include "test_main.h"
#include "util/fmt.h"
#include "util/json_reader.h"
#include "util/json_writer.h"
#include "util/timeconv.h"
#include "util/net_validate.h"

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

/** @brief Ayrıştırma, iç içe atlama ve kaçış çözme. */
static void test_reader(void)
{
    char js[] = "{\"id\":null,\"o\":{\"x\":[1,2,{\"y\":3}]},\"name\":\"a\\\"b\\n\\u00e7\\ud83d\\ude00\","
                "\"autorun\":true,\"n\":-42}";
    json_doc_t d;
    char buf[32];
    bool b = false;
    int32_t n = 0;

    CHECK(json_parse(&d, js, strlen(js)));
    CHECK(json_is_null(&d, 0, "id"));
    CHECK(json_get_bool(&d, 0, "autorun", &b) && b);
    CHECK(json_get_int(&d, 0, "n", &n) && n == -42);
    CHECK(json_get_str(&d, 0, "name", buf, sizeof buf));
    CHECK_STR(buf, "a\"b\n\xc3\xa7\xf0\x9f\x98\x80");
    CHECK(json_obj_get(&d, 0, "y") < 0);
    CHECK(json_obj_get(&d, json_obj_get(&d, 0, "o"), "x") > 0);
    CHECK(!json_get_str(&d, 0, "missing", buf, sizeof buf));
}

/** @brief Unix <-> takvim dönüşümü ve biçimlendirme. */
static void test_time(void)
{
    civil_time_t c;
    char buf[24];

    unix_to_civil(1796198280U, &c);           /* 2026-12-02 07:58:00 UTC */
    CHECK(c.year == 2026 && c.month == 12 && c.day == 2 && c.hour == 7 && c.min == 58);
    CHECK(c.wday == 3);                       /* Çarşamba */
    CHECK(civil_to_unix(&c) == 1796198280U);
    unix_to_civil(951782400U, &c);            /* 2000-02-29 */
    CHECK(c.year == 2000 && c.month == 2 && c.day == 29);
    format_datetime(1796198280U, 180, buf, sizeof buf);
    CHECK_STR(buf, "2026-12-02 10:58");
    format_datetime(0, 180, buf, sizeof buf);
    CHECK_STR(buf, "\xE2\x80\x93");
}

/** @brief Metinden adres (test kısayolu). */
static uint32_t A(const char *s)
{
    uint32_t v = 0;
    if (s[0] != '\0') {
        CHECK(fmt_parse_ip(s, &v));
    }
    return v;
}

/** @brief Ağ doğrulama kuralları (arayüz validateNet ile aynı). */
static void test_netval(void)
{
    CHECK(net_mask_valid(A("255.255.255.0")));
    CHECK(net_mask_valid(A("255.255.255.255")));
    CHECK(!net_mask_valid(A("255.0.255.0")));
    CHECK(!net_mask_valid(A("0.0.0.0")));
    CHECK(app_ok(net_validate_static(A("192.168.1.50"), A("255.255.255.0"), A("192.168.1.1"))));
    CHECK(app_ok(net_validate_static(A("192.168.1.50"), A("255.255.255.0"), A(""))));
    CHECK(!app_ok(net_validate_static(A("192.168.1.0"), A("255.255.255.0"), A(""))));
    CHECK(!app_ok(net_validate_static(A("192.168.1.255"), A("255.255.255.0"), A(""))));
    CHECK(app_ok(net_validate_static(A("10.0.0.1"), A("255.255.255.255"), A(""))));
    CHECK(!app_ok(net_validate_static(A("192.168.1.50"), A("255.255.255.0"), A("192.168.2.1"))));
    CHECK(net_hostname_valid("h723-lab"));
    CHECK(!net_hostname_valid("h723_lab"));
    CHECK(!net_hostname_valid(""));
}

/** @brief Test giriş noktası. */
int main(void)
{
    test_json();
    test_fmt();
    test_reader();
    test_time();
    test_netval();
    return TEST_RESULT();
}
