/**
 * @file    json_reader.c
 * @brief   jsmn üzerine yardımcı fonksiyonlar.
 */
#undef JSMN_HEADER
#define JSMN_STATIC
#include "jsmn.h"

#include "util/json_reader.h"

#include <stdlib.h>
#include <string.h>

/**
 * @brief Metni token'lara ayırır; kökün nesne olduğunu doğrular.
 */
bool json_parse(json_doc_t *d, char *js, size_t len)
{
    jsmn_parser p;

    d->js = js;
    jsmn_init(&p);
    d->count = jsmn_parse(&p, js, len, d->tok, JSON_MAX_TOKENS);
    return d->count > 0 && d->tok[0].type == JSMN_OBJECT;
}

/**
 * @brief Bir token'ı (alt ağacıyla birlikte) atlar.
 */
int json_skip(const json_doc_t *d, int i)
{
    int pending = 1;

    while (pending > 0 && i < d->count) {
        const jsmntok_t *t = &d->tok[i];

        pending--;
        if (t->type == JSMN_OBJECT) {
            pending += 2 * t->size;
        } else if (t->type == JSMN_ARRAY) {
            pending += t->size;
        }
        i++;
    }
    return i;
}

/** @brief Token metnini s ile karşılaştırır. */
bool json_tok_eq(const json_doc_t *d, int i, const char *s)
{
    const jsmntok_t *t = &d->tok[i];
    const size_t n = (size_t)(t->end - t->start);

    return strlen(s) == n && memcmp(d->js + t->start, s, n) == 0;
}

/**
 * @brief Nesnenin anahtarları arasında arar.
 */
int json_obj_get(const json_doc_t *d, int obj, const char *key)
{
    int i;

    if (obj < 0 || obj >= d->count || d->tok[obj].type != JSMN_OBJECT) {
        return -1;
    }
    i = obj + 1;
    for (int k = 0; k < d->tok[obj].size && i < d->count; k++) {
        if (d->tok[i].type == JSMN_STRING && json_tok_eq(d, i, key)) {
            return (i + 1 < d->count) ? i + 1 : -1;
        }
        i = json_skip(d, i + 1);    /* anahtarı ve değerini atla */
    }
    return -1;
}

/**
 * @brief 4 hex haneyi sayıya çevirir.
 * @return Geçersizse -1
 */
static int32_t hex4(const char *s)
{
    int32_t v = 0;

    for (int i = 0; i < 4; i++) {
        char c = s[i];
        v <<= 4;
        if (c >= '0' && c <= '9')      { v |= c - '0'; }
        else if (c >= 'a' && c <= 'f') { v |= c - 'a' + 10; }
        else if (c >= 'A' && c <= 'F') { v |= c - 'A' + 10; }
        else { return -1; }
    }
    return v;
}

/**
 * @brief Unicode kod noktasını UTF-8 olarak yazar.
 * @return Yazılan bayt sayısı
 */
static size_t utf8_put(char *o, uint32_t cp)
{
    if (cp < 0x80U)    { o[0] = (char)cp; return 1; }
    if (cp < 0x800U)   { o[0] = (char)(0xC0U | (cp >> 6)); o[1] = (char)(0x80U | (cp & 0x3FU)); return 2; }
    if (cp < 0x10000U) {
        o[0] = (char)(0xE0U | (cp >> 12)); o[1] = (char)(0x80U | ((cp >> 6) & 0x3FU));
        o[2] = (char)(0x80U | (cp & 0x3FU));
        return 3;
    }
    o[0] = (char)(0xF0U | (cp >> 18)); o[1] = (char)(0x80U | ((cp >> 12) & 0x3FU));
    o[2] = (char)(0x80U | ((cp >> 6) & 0x3FU)); o[3] = (char)(0x80U | (cp & 0x3FU));
    return 4;
}

/**
 * @brief String token'ını yerinde çözer. Çıktı girdiden hiçbir zaman uzun değildir.
 */
bool json_tok_str(json_doc_t *d, int i, char **out, size_t *len)
{
    const jsmntok_t *t;
    char *r, *w, *end;

    if (i < 0 || i >= d->count || d->tok[i].type != JSMN_STRING) {
        return false;
    }
    t = &d->tok[i];
    r = w = d->js + t->start;
    end = d->js + t->end;
    *out = r;

    while (r < end) {
        if (*r != '\\') {
            *w++ = *r++;
            continue;
        }
        if (++r >= end) {
            return false;
        }
        switch (*r++) {
        case '"':  *w++ = '"';  break;
        case '\\': *w++ = '\\'; break;
        case '/':  *w++ = '/';  break;
        case 'b':  *w++ = '\b'; break;
        case 'f':  *w++ = '\f'; break;
        case 'n':  *w++ = '\n'; break;
        case 'r':  *w++ = '\r'; break;
        case 't':  *w++ = '\t'; break;
        case 'u': {
            int32_t cp = (end - r >= 4) ? hex4(r) : -1;
            if (cp < 0) {
                return false;
            }
            r += 4;
            /* UTF-16 vekil çifti */
            if (cp >= 0xD800 && cp <= 0xDBFF && end - r >= 6 && r[0] == '\\' && r[1] == 'u') {
                int32_t lo = hex4(r + 2);
                if (lo >= 0xDC00 && lo <= 0xDFFF) {
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    r += 6;
                }
            }
            w += utf8_put(w, (uint32_t)cp);
            break;
        }
        default:
            return false;
        }
    }
    *w = '\0';
    if (len != NULL) {
        *len = (size_t)(w - *out);
    }
    return true;
}

/**
 * @brief String değeri kopyalar (sınır kontrollü).
 */
bool json_get_str(json_doc_t *d, int obj, const char *key, char *buf, size_t cap)
{
    char *s;
    size_t n;

    if (!json_tok_str(d, json_obj_get(d, obj, key), &s, &n) || n >= cap) {
        return false;
    }
    memcpy(buf, s, n + 1U);
    return true;
}

/**
 * @brief Primitive token'ın ilk karakterini döndürür (yoksa '\0').
 */
static char prim_first(const json_doc_t *d, int i)
{
    return (i >= 0 && d->tok[i].type == JSMN_PRIMITIVE) ? d->js[d->tok[i].start] : '\0';
}

/** @brief true/false değeri okur. */
bool json_get_bool(const json_doc_t *d, int obj, const char *key, bool *v)
{
    char c = prim_first(d, json_obj_get(d, obj, key));

    if (c != 't' && c != 'f') {
        return false;
    }
    *v = (c == 't');
    return true;
}

/** @brief Tamsayı değeri okur. */
bool json_get_int(const json_doc_t *d, int obj, const char *key, int32_t *v)
{
    int i = json_obj_get(d, obj, key);
    char c = prim_first(d, i);

    if (c != '-' && (c < '0' || c > '9')) {
        return false;
    }
    *v = (int32_t)strtol(d->js + d->tok[i].start, NULL, 10);
    return true;
}

/** @brief Değerin null olup olmadığını kontrol eder. */
bool json_is_null(const json_doc_t *d, int obj, const char *key)
{
    return prim_first(d, json_obj_get(d, obj, key)) == 'n';
}
