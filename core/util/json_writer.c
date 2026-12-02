/**
 * @file    json_writer.c
 * @brief   Akış tabanlı JSON yazıcı gerçekleştirimi.
 */
#include "util/json_writer.h"

#include <string.h>

/** @brief Ham baytları çıkışa iletir. */
static void out(json_writer_t *w, const char *s, size_t n)
{
    if (n > 0U) {
        w->sink(w->ctx, s, n);
    }
}

/** @brief Tek karakter yazar. */
static void outc(json_writer_t *w, char c)
{
    out(w, &c, 1);
}

/**
 * @brief Bir değer/anahtar yazılmadan önce gerekiyorsa virgül ekler.
 */
static void separator(json_writer_t *w)
{
    if (w->after_key) {
        w->after_key = false;
        return;
    }
    if (w->depth > 0U) {
        if (!w->first[w->depth]) {
            outc(w, ',');
        }
        w->first[w->depth] = false;
    }
}

/** @brief Yeni bir iç içe seviye açar. */
static void push(json_writer_t *w, char c)
{
    separator(w);
    outc(w, c);
    if (w->depth + 1U < JW_MAX_DEPTH) {
        w->depth++;
        w->first[w->depth] = true;
    }
}

/** @brief Mevcut seviyeyi kapatır. */
static void pop(json_writer_t *w, char c)
{
    outc(w, c);
    if (w->depth > 0U) {
        w->depth--;
    }
}

/**
 * @brief Yazıcıyı başlangıç durumuna getirir.
 */
void jw_init(json_writer_t *w, jw_sink_fn sink, void *ctx)
{
    memset(w, 0, sizeof *w);
    w->sink = sink;
    w->ctx  = ctx;
}

/** @brief '{' açar. */
void jw_obj_begin(json_writer_t *w) { push(w, '{'); }
/** @brief '}' kapatır. */
void jw_obj_end(json_writer_t *w)   { pop(w, '}'); }
/** @brief '[' açar. */
void jw_arr_begin(json_writer_t *w) { push(w, '['); }
/** @brief ']' kapatır. */
void jw_arr_end(json_writer_t *w)   { pop(w, ']'); }

/**
 * @brief String içeriğini JSON kaçışlarıyla (\" \\ \n \uXXXX) yazar.
 *        UTF-8 baytları olduğu gibi geçer.
 */
static void escaped(json_writer_t *w, const char *s, size_t n)
{
    static const char hex[] = "0123456789abcdef";
    size_t run = 0;

    for (size_t i = 0; i < n; i++) {
        const unsigned char c = (unsigned char)s[i];
        const char *esc = NULL;
        char ubuf[6];

        switch (c) {
        case '"':  esc = "\\\""; break;
        case '\\': esc = "\\\\"; break;
        case '\n': esc = "\\n";  break;
        case '\r': esc = "\\r";  break;
        case '\t': esc = "\\t";  break;
        default:
            if (c < 0x20U) {
                ubuf[0] = '\\'; ubuf[1] = 'u'; ubuf[2] = '0'; ubuf[3] = '0';
                ubuf[4] = hex[c >> 4]; ubuf[5] = hex[c & 0xFU];
                out(w, s + i - run, run);
                run = 0;
                out(w, ubuf, sizeof ubuf);
                continue;
            }
            run++;
            continue;
        }
        out(w, s + i - run, run);
        run = 0;
        out(w, esc, strlen(esc));
    }
    out(w, s + n - run, run);
}

/** @brief Nesne anahtarı yazar. */
void jw_key(json_writer_t *w, const char *key)
{
    separator(w);
    outc(w, '"');
    escaped(w, key, strlen(key));
    out(w, "\":", 2);
    w->after_key = true;
}

/** @brief En fazla n baytlık string değer yazar ('\0' görülürse durur). */
void jw_strn(json_writer_t *w, const char *s, size_t n)
{
    size_t len = 0;

    while (len < n && s[len] != '\0') {
        len++;
    }
    separator(w);
    outc(w, '"');
    escaped(w, s, len);
    outc(w, '"');
}

/** @brief Akış string'ini başlatır. */
void jw_str_begin(json_writer_t *w)
{
    separator(w);
    outc(w, '"');
}

/** @brief Akış string'ine parça ekler. */
void jw_str_chunk(json_writer_t *w, const char *s, size_t n)
{
    escaped(w, s, n);
}

/** @brief Akış string'ini kapatır. */
void jw_str_end(json_writer_t *w)
{
    outc(w, '"');
}

/** @brief '\0' sonlu string değer yazar. */
void jw_str(json_writer_t *w, const char *s)
{
    jw_strn(w, s, strlen(s));
}

/**
 * @brief Pozitif bir sayıyı ondalık metne çevirir.
 * @return Yazılan karakter sayısı
 */
static size_t u64_to_str(uint64_t v, char *buf)
{
    char tmp[21];
    size_t n = 0;

    do {
        tmp[n++] = (char)('0' + (v % 10U));
        v /= 10U;
    } while (v != 0U);
    for (size_t i = 0; i < n; i++) {
        buf[i] = tmp[n - 1U - i];
    }
    return n;
}

/** @brief İşaretli tamsayı yazar. */
void jw_int(json_writer_t *w, int64_t v)
{
    char buf[24];
    size_t n = 0;
    uint64_t u = (v < 0) ? (uint64_t)(-(v + 1)) + 1U : (uint64_t)v;

    separator(w);
    if (v < 0) {
        buf[n++] = '-';
    }
    n += u64_to_str(u, buf + n);
    out(w, buf, n);
}

/** @brief Sabit noktalı sayı yazar (ör. 1234, 2 -> 12.34). */
void jw_fixed(json_writer_t *w, int64_t scaled, uint8_t decimals)
{
    static const uint32_t pow10[] = { 1, 10, 100, 1000, 10000, 100000, 1000000 };
    char buf[32];
    size_t n = 0;
    uint64_t u = (scaled < 0) ? (uint64_t)(-(scaled + 1)) + 1U : (uint64_t)scaled;

    if (decimals > 6U) {
        decimals = 6U;
    }
    separator(w);
    if (scaled < 0) {
        buf[n++] = '-';
    }
    n += u64_to_str(u / pow10[decimals], buf + n);
    if (decimals > 0U) {
        uint64_t frac = u % pow10[decimals];
        buf[n++] = '.';
        for (int i = (int)decimals - 1; i >= 0; i--) {
            buf[n + (size_t)i] = (char)('0' + (frac % 10U));
            frac /= 10U;
        }
        n += decimals;
    }
    out(w, buf, n);
}

/** @brief true / false yazar. */
void jw_bool(json_writer_t *w, bool v)
{
    separator(w);
    out(w, v ? "true" : "false", v ? 4U : 5U);
}

/** @brief null yazar. */
void jw_null(json_writer_t *w)
{
    separator(w);
    out(w, "null", 4);
}

/** @brief Hazır JSON parçasını değer olarak yazar. */
void jw_raw(json_writer_t *w, const char *json)
{
    separator(w);
    out(w, json, strlen(json));
}

/** @brief "k":"v" çifti yazar. */
void jw_kv_str(json_writer_t *w, const char *k, const char *v)
{
    jw_key(w, k);
    jw_str(w, v);
}

/** @brief "k":sayı çifti yazar. */
void jw_kv_int(json_writer_t *w, const char *k, int64_t v)
{
    jw_key(w, k);
    jw_int(w, v);
}

/** @brief "k":true/false çifti yazar. */
void jw_kv_bool(json_writer_t *w, const char *k, bool v)
{
    jw_key(w, k);
    jw_bool(w, v);
}

/** @brief "k":null çifti yazar. */
void jw_kv_null(json_writer_t *w, const char *k)
{
    jw_key(w, k);
    jw_null(w);
}

/** @brief "k":sabit noktalı sayı çifti yazar. */
void jw_kv_fixed(json_writer_t *w, const char *k, int64_t scaled, uint8_t decimals)
{
    jw_key(w, k);
    jw_fixed(w, scaled, decimals);
}
