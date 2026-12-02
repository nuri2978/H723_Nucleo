/**
 * @file    script_store.h
 * @brief   Script kayıtları: meta, kaynak kod ve derlenmiş modül (wasm/aot).
 *
 * Anahtarlar: "scripts/<id>.meta", "scripts/<id>.src", "scripts/<id>.bin".
 */
#ifndef SCRIPT_STORE_H
#define SCRIPT_STORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "util/app_err.h"

#define SCRIPT_MAX_COUNT   8
#define SCRIPT_NAME_MAX    24
#define SCRIPT_DESC_MAX    80                       /* karakter (UTF-8 kod noktası) */
#define SCRIPT_DESC_BYTES  (SCRIPT_DESC_MAX * 2)          /* Türkçe karakterler 2 bayt */
#define SCRIPT_SRC_MAX     (16U * 1024U)
#define SCRIPT_BIN_MAX     (32U * 1024U)

/** @brief Derlenmiş modül türü. */
typedef enum {
    SCRIPT_BIN_NONE = 0,
    SCRIPT_BIN_WASM = 1,
    SCRIPT_BIN_AOT  = 2
} script_bin_t;

/** @brief Script meta verisi (kalıcı). */
typedef struct {
    uint32_t magic;
    int32_t  id;
    char     name[SCRIPT_NAME_MAX + 1];
    char     desc[SCRIPT_DESC_BYTES + 1];
    bool     autorun;
    uint8_t  bin_type;
    uint32_t bin_size;
    uint32_t updated;       /* unix, 0 = bilinmiyor */
} script_meta_t;

/** @brief Store kilidini hazırlar. */
void script_store_init(void);

/**
 * @brief Script gezinme callback'i.
 * @return Devam etmek için true
 */
typedef bool (*script_iter_fn)(const script_meta_t *meta, void *ctx);

/**
 * @brief Tüm script'leri id sırasıyla, tek tek gezer (stack'te tek kayıt tutulur).
 * @return Gezilen script sayısı
 */
size_t script_store_foreach(script_iter_fn fn, void *ctx);

/** @brief Tek script'in meta verisi. */
bool script_store_get(int32_t id, script_meta_t *meta);

/** @brief Ada göre id bulur. */
bool script_store_find_by_name(const char *name, int32_t *id);

/** @brief Autorun işaretli script'i bulur. */
bool script_store_find_autorun(int32_t *id);

/**
 * @brief Yeni script oluşturur (id < 0) veya günceller.
 *        Ad kuralı ^[a-zA-Z0-9_-]{1,24}$ ve benzersizlik; autorun tekildir.
 */
app_err_t script_store_save(int32_t id, const char *name, const char *desc,
                            const char *src, size_t src_len, bool autorun, int32_t *out_id);

/** @brief Derlenmiş modülü kaydeder (magic kontrolüyle, <= 32 KB). */
app_err_t script_store_set_bin(int32_t id, const uint8_t *data, size_t len);

/** @brief Script'i ve tüm dosyalarını siler. */
app_err_t script_store_delete(int32_t id);

/** @brief Kaynak kodun parçasını okur. */
int script_store_read_src(int32_t id, size_t offset, char *buf, size_t len);

/** @brief Modülü buffer'a okur; uzunluğu döndürür (<0 hata). */
int script_store_read_bin(int32_t id, uint8_t *buf, size_t cap);

/** @brief Modül başlığından türü belirler. */
script_bin_t script_bin_detect(const uint8_t *data, size_t len);

/** @brief "wasm" / "aot". */
const char *script_bin_name(uint8_t type);

/** @brief Script adı kuralını kontrol eder. */
bool script_name_valid(const char *name);

#endif /* SCRIPT_STORE_H */
