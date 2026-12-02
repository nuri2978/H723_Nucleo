/**
 * @file    json_writer.h
 * @brief   Bellek ayırmayan, akış tabanlı JSON yazıcı.
 *
 * Çıktı bir "sink" fonksiyonuna parça parça verilir (ör. HTTP yanıt buffer'ı).
 * Virgüller iç içe derinlik takibiyle otomatik eklenir.
 */
#ifndef JSON_WRITER_H
#define JSON_WRITER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define JW_MAX_DEPTH 16

typedef void (*jw_sink_fn)(void *ctx, const char *data, size_t len);

typedef struct {
    jw_sink_fn sink;
    void      *ctx;
    uint8_t    depth;
    bool       after_key;
    bool       first[JW_MAX_DEPTH];
} json_writer_t;

/** @brief Yazıcıyı bir çıkış fonksiyonuna bağlar. */
void jw_init(json_writer_t *w, jw_sink_fn sink, void *ctx);

/** @brief '{' açar. */
void jw_obj_begin(json_writer_t *w);
/** @brief '}' kapatır. */
void jw_obj_end(json_writer_t *w);
/** @brief '[' açar. */
void jw_arr_begin(json_writer_t *w);
/** @brief ']' kapatır. */
void jw_arr_end(json_writer_t *w);

/** @brief Nesne anahtarı yazar ("key":). */
void jw_key(json_writer_t *w, const char *key);

/** @brief Kaçış karakterleriyle string değer yazar. */
void jw_str(json_writer_t *w, const char *s);
/** @brief En fazla n baytlık string değer yazar. */
void jw_strn(json_writer_t *w, const char *s, size_t n);
/** @brief Parça parça yazılacak bir string değeri açar ('"'). */
void jw_str_begin(json_writer_t *w);
/** @brief Açık string'e kaçışlı parça ekler. */
void jw_str_chunk(json_writer_t *w, const char *s, size_t n);
/** @brief Açık string'i kapatır ('"'). */
void jw_str_end(json_writer_t *w);
/** @brief İşaretli tamsayı yazar. */
void jw_int(json_writer_t *w, int64_t v);
/** @brief true/false yazar. */
void jw_bool(json_writer_t *w, bool v);
/** @brief null yazar. */
void jw_null(json_writer_t *w);
/**
 * @brief Sabit noktalı sayı yazar: jw_fixed(w, 1234, 1) -> 123.4
 * @param decimals 0..6 ondalık hane
 */
void jw_fixed(json_writer_t *w, int64_t scaled, uint8_t decimals);
/** @brief Önceden biçimlendirilmiş ham JSON değeri yazar. */
void jw_raw(json_writer_t *w, const char *json);

/* --- Kısayollar: anahtar + değer ------------------------------------- */
void jw_kv_str(json_writer_t *w, const char *k, const char *v);
void jw_kv_int(json_writer_t *w, const char *k, int64_t v);
void jw_kv_bool(json_writer_t *w, const char *k, bool v);
void jw_kv_fixed(json_writer_t *w, const char *k, int64_t scaled, uint8_t decimals);
void jw_kv_null(json_writer_t *w, const char *k);

#endif /* JSON_WRITER_H */
