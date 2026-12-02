/**
 * @file    script_store.c
 * @brief   Script kayıtlarının kalıcı depolaması ve doğrulama kuralları.
 */
#include "script/script_store.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"

#include "sys/clock.h"
#include "sys/storage.h"

#define META_MAGIC  0x3254454DUL     /* "MET2" */
#define KEY_MAX     32

static SemaphoreHandle_t s_mutex;

/** @brief "scripts/<id>.<ext>" anahtarını üretir. */
static void make_key(char key[KEY_MAX], int32_t id, const char *ext)
{
    snprintf(key, KEY_MAX, "scripts/%ld.%s", (long)id, ext);
}

/** @brief Meta'yı okur ve doğrular. */
static bool read_meta(int32_t id, script_meta_t *m)
{
    char key[KEY_MAX];

    make_key(key, id, "meta");
    return storage_read(key, m, sizeof *m) == (int)sizeof *m && m->magic == META_MAGIC && m->id == id;
}

/** @brief Meta'yı yazar. */
static bool write_meta(const script_meta_t *m)
{
    char key[KEY_MAX];

    make_key(key, m->id, "meta");
    return storage_write(key, m, sizeof *m) == STORAGE_OK;
}

/** @brief Store kilidini oluşturur. */
void script_store_init(void)
{
    s_mutex = xSemaphoreCreateMutex();
}

/** @brief Script adı kuralı: ^[a-zA-Z0-9_-]{1,24}$ */
bool script_name_valid(const char *name)
{
    const size_t n = strlen(name);

    if (n == 0U || n > SCRIPT_NAME_MAX) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        if (!isalnum((unsigned char)name[i]) && name[i] != '_' && name[i] != '-') {
            return false;
        }
    }
    return true;
}

/** @brief UTF-8 metindeki karakter (kod noktası) sayısı. */
static size_t utf8_len(const char *s)
{
    size_t n = 0;

    for (; *s != '\0'; s++) {
        n += (((unsigned char)*s & 0xC0U) != 0x80U) ? 1U : 0U;
    }
    return n;
}

/** @brief Gezinme bağlamı: ".meta" anahtarlarından id toplar. */
typedef struct {
    int32_t ids[SCRIPT_MAX_COUNT * 2];
    size_t  count;
} id_list_t;

/** @brief storage_foreach callback'i: meta anahtarından id çıkarır. */
static bool collect_id(const char *key, size_t len, void *ctx)
{
    id_list_t *l = ctx;
    const char *dot = strrchr(key, '.');

    (void)len;
    if (dot != NULL && strcmp(dot, ".meta") == 0 && l->count < sizeof l->ids / sizeof l->ids[0]) {
        l->ids[l->count++] = (int32_t)strtol(key + 8, NULL, 10);    /* "scripts/" */
    }
    return true;
}

/** @brief qsort karşılaştırıcısı (artan id). */
static int cmp_id(const void *a, const void *b)
{
    const int32_t x = *(const int32_t *)a, y = *(const int32_t *)b;

    return (x > y) - (x < y);
}

/** @brief Tüm id'leri sıralı olarak toplar. */
static void list_ids(id_list_t *l)
{
    l->count = 0;
    storage_foreach("scripts/", collect_id, l);
    qsort(l->ids, l->count, sizeof l->ids[0], cmp_id);
}

/** @brief Script'leri listeler. */
size_t script_store_list(script_meta_t *out, size_t max)
{
    id_list_t ids;
    size_t n = 0;

    list_ids(&ids);
    for (size_t i = 0; i < ids.count && n < max; i++) {
        if (read_meta(ids.ids[i], &out[n])) {
            n++;
        }
    }
    return n;
}

/** @brief Tek script meta'sı. */
bool script_store_get(int32_t id, script_meta_t *meta)
{
    return read_meta(id, meta);
}

/** @brief Ada göre arama. */
bool script_store_find_by_name(const char *name, int32_t *id)
{
    script_meta_t all[SCRIPT_MAX_COUNT];
    const size_t n = script_store_list(all, SCRIPT_MAX_COUNT);

    for (size_t i = 0; i < n; i++) {
        if (strcmp(all[i].name, name) == 0) {
            *id = all[i].id;
            return true;
        }
    }
    return false;
}

/** @brief Autorun script'i bulur. */
bool script_store_find_autorun(int32_t *id)
{
    script_meta_t all[SCRIPT_MAX_COUNT];
    const size_t n = script_store_list(all, SCRIPT_MAX_COUNT);

    for (size_t i = 0; i < n; i++) {
        if (all[i].autorun) {
            *id = all[i].id;
            return true;
        }
    }
    return false;
}

/**
 * @brief Kaydetme: doğrulama, autorun tekilliği, önce kaynak sonra meta yazımı.
 */
app_err_t script_store_save(int32_t id, const char *name, const char *desc,
                            const char *src, size_t src_len, bool autorun, int32_t *out_id)
{
    script_meta_t all[SCRIPT_MAX_COUNT];
    script_meta_t meta;
    char key[KEY_MAX];
    int32_t max_id = 0;
    app_err_t err = APP_OK;
    size_t n;

    if (!script_name_valid(name)) {
        return APP_ERR(400, "Geçersiz ad (harf, rakam, _ -; en fazla 24)");
    }
    if (strlen(desc) > SCRIPT_DESC_BYTES || utf8_len(desc) > SCRIPT_DESC_MAX) {
        return APP_ERR(400, "Açıklama en fazla 80 karakter");
    }
    if (src_len > SCRIPT_SRC_MAX) {
        return APP_ERR(413, "Kaynak kod en fazla 16 KB");
    }

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    n = script_store_list(all, SCRIPT_MAX_COUNT);
    memset(&meta, 0, sizeof meta);
    for (size_t i = 0; i < n; i++) {
        if (all[i].id > max_id) {
            max_id = all[i].id;
        }
        if (strcmp(all[i].name, name) == 0 && all[i].id != id) {
            err = APP_ERR(409, "Bu ad zaten var");
        }
        if (all[i].id == id) {
            meta = all[i];
        }
    }
    if (app_ok(err) && id >= 0 && meta.magic != META_MAGIC) {
        err = APP_ERR(404, "Script bulunamadı");
    }
    if (app_ok(err) && id < 0 && n >= SCRIPT_MAX_COUNT) {
        err = APP_ERR(400, "En fazla 8 script");
    }
    if (!app_ok(err)) {
        xSemaphoreGive(s_mutex);
        return err;
    }

    if (id < 0) {
        meta.magic = META_MAGIC;
        meta.id = max_id + 1;
    }
    strcpy(meta.name, name);
    strcpy(meta.desc, desc);
    meta.autorun = autorun;
    meta.updated = clock_now();

    make_key(key, meta.id, "src");
    if (storage_write(key, src, src_len) != STORAGE_OK || !write_meta(&meta)) {
        err = APP_ERR(507, "Depolama dolu veya yazma hatası");
    } else if (autorun) {
        /* Aynı anda tek autorun: diğerlerinin bayrağını kaldır. */
        for (size_t i = 0; i < n; i++) {
            if (all[i].autorun && all[i].id != meta.id) {
                all[i].autorun = false;
                (void)write_meta(&all[i]);
            }
        }
    }
    xSemaphoreGive(s_mutex);
    *out_id = meta.id;
    return err;
}

/** @brief Başlıktan modül türü. */
script_bin_t script_bin_detect(const uint8_t *data, size_t len)
{
    if (len < 8U || data[0] != 0x00 || data[1] != 0x61) {
        return SCRIPT_BIN_NONE;
    }
    if (data[2] == 0x73 && data[3] == 0x6D) {
        return SCRIPT_BIN_WASM;       /* \0asm */
    }
    if (data[2] == 0x6F && data[3] == 0x74) {
        return SCRIPT_BIN_AOT;        /* \0aot */
    }
    return SCRIPT_BIN_NONE;
}

/** @brief Tür adı. */
const char *script_bin_name(uint8_t type)
{
    return type == SCRIPT_BIN_AOT ? "aot" : "wasm";
}

/** @brief Modülü kaydeder ve meta'yı günceller. */
app_err_t script_store_set_bin(int32_t id, const uint8_t *data, size_t len)
{
    const script_bin_t type = script_bin_detect(data, len);
    script_meta_t meta;
    char key[KEY_MAX];
    app_err_t err = APP_OK;

    if (len > SCRIPT_BIN_MAX) {
        return APP_ERR(413, "Modül 32 KB sınırını aşıyor");
    }
    if (type == SCRIPT_BIN_NONE) {
        return APP_ERR(400, "Geçersiz dosya: WASM/AOT başlığı yok");
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (!read_meta(id, &meta)) {
        err = APP_ERR(404, "Script bulunamadı");
    } else {
        make_key(key, id, "bin");
        meta.bin_type = (uint8_t)type;
        meta.bin_size = (uint32_t)len;
        meta.updated  = clock_now();
        if (storage_write(key, data, len) != STORAGE_OK || !write_meta(&meta)) {
            err = APP_ERR(507, "Depolama dolu veya yazma hatası");
        }
    }
    xSemaphoreGive(s_mutex);
    return err;
}

/** @brief Script'i siler (önce meta: yarım kalırsa liste dışında kalır). */
app_err_t script_store_delete(int32_t id)
{
    script_meta_t meta;
    char key[KEY_MAX];
    app_err_t err = APP_OK;

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (!read_meta(id, &meta)) {
        err = APP_ERR(404, "Script bulunamadı");
    } else {
        static const char *const exts[] = { "meta", "src", "bin" };
        for (size_t i = 0; i < 3U; i++) {
            make_key(key, id, exts[i]);
            if (storage_delete(key) != STORAGE_OK) {
                err = APP_ERR(500, "Silme hatası (depolama)");
            }
        }
    }
    xSemaphoreGive(s_mutex);
    return err;
}

/** @brief Kaynak kodun parçası. */
int script_store_read_src(int32_t id, size_t offset, char *buf, size_t len)
{
    char key[KEY_MAX];

    make_key(key, id, "src");
    return storage_read_part(key, offset, buf, len);
}

/** @brief Modülü okur. */
int script_store_read_bin(int32_t id, uint8_t *buf, size_t cap)
{
    char key[KEY_MAX];
    int n;

    make_key(key, id, "bin");
    n = storage_read(key, buf, cap);
    return (n > (int)cap) ? STORAGE_ERROR : n;
}
