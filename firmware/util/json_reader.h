/**
 * @file    json_reader.h
 * @brief   jsmn tabanlı, bellek ayırmayan JSON okuyucu. Stringler yerinde çözülür.
 */
#ifndef JSON_READER_H
#define JSON_READER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define JSMN_HEADER
#include "jsmn.h"

#define JSON_MAX_TOKENS 64

typedef struct {
    char     *js;
    jsmntok_t tok[JSON_MAX_TOKENS];
    int       count;
} json_doc_t;

/**
 * @brief JSON metnini ayrıştırır; kök bir nesne olmalıdır (token 0).
 * @param js  Değiştirilebilir buffer (stringler yerinde çözülür)
 */
bool json_parse(json_doc_t *d, char *js, size_t len);

/** @brief i. token ve tüm alt token'larından sonraki indeksi döndürür. */
int json_skip(const json_doc_t *d, int i);

/** @brief Nesnedeki anahtarın değer token'ının indeksi, yoksa -1. */
int json_obj_get(const json_doc_t *d, int obj, const char *key);

/**
 * @brief String token'ını yerinde çözer (\n, \", \uXXXX -> UTF-8) ve '\0' ile bitirir.
 * @param[out] out Çözülmüş metnin başlangıcı
 * @param[out] len Bayt uzunluğu (NULL olabilir)
 */
bool json_tok_str(json_doc_t *d, int i, char **out, size_t *len);

/** @brief Token'ın metni verilen string'e eşit mi (ham karşılaştırma)? */
bool json_tok_eq(const json_doc_t *d, int i, const char *s);

/** @brief Anahtarın string değerini buf'a kopyalar; tip/uzunluk uymazsa false. */
bool json_get_str(json_doc_t *d, int obj, const char *key, char *buf, size_t cap);

/** @brief Anahtarın bool değerini okur. */
bool json_get_bool(const json_doc_t *d, int obj, const char *key, bool *v);

/** @brief Anahtarın tamsayı değerini okur. */
bool json_get_int(const json_doc_t *d, int obj, const char *key, int32_t *v);

/** @brief Anahtar mevcut ve null mı? */
bool json_is_null(const json_doc_t *d, int obj, const char *key);

#endif /* JSON_READER_H */
