/**
 * @file    storage.c
 * @brief   FlashDB KVDB sarmalayıcısı ve tek yazıcılı Storage task'ı.
 */
#include "sys/storage.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "queue.h"
#include "semphr.h"
#include "task.h"

#include "fal.h"
#include "flashdb.h"

#include "stm32h7xx_hal.h"
#include "drivers/flash_onchip.h"
#include "sys/log.h"

#define STORAGE_QUEUE_LEN     4
#define STORAGE_TASK_STACK    1024U     /* word */
#define STORAGE_TASK_PRIO     4
#define STORAGE_NOTIFY_INDEX  1

/** @brief Kuyruktaki yazma isteği (çağıranın stack'inde yaşar). */
typedef struct {
    bool         is_delete;
    const char  *key;
    const void  *data;
    size_t       len;
    TaskHandle_t caller;
} storage_req_t;

static struct fdb_kvdb   s_kvdb;
static SemaphoreHandle_t s_mutex;
static QueueHandle_t     s_queue;
static bool              s_ready;

/* ======================================================================== */
/*  FAL flash cihazı                                                          */
/* ======================================================================== */

/** @brief FAL init: bir şey gerekmiyor. */
static int fal_dev_init(void)
{
    return 0;
}

/** @brief FAL okuma: flash doğrudan belleğe eşlenmiştir. */
static int fal_dev_read(long offset, uint8_t *buf, size_t size)
{
    memcpy(buf, (const void *)(FLASH_STORAGE_ADDR + (uint32_t)offset), size);
    return (int)size;
}

/** @brief FAL yazma: 32 bayt hizalı kelime yazımı. */
static int fal_dev_write(long offset, const uint8_t *buf, size_t size)
{
    return flash_program(FLASH_STORAGE_ADDR + (uint32_t)offset, buf, size) == 0 ? (int)size : -1;
}

/** @brief FAL silme: istenen aralığı kapsayan 128 KB sektörleri siler. */
static int fal_dev_erase(long offset, size_t size)
{
    uint32_t addr = FLASH_STORAGE_ADDR + ((uint32_t)offset & ~(FLASH_SECTOR_SIZE - 1U));
    const uint32_t end = FLASH_STORAGE_ADDR + (uint32_t)offset + size;

    for (; addr < end; addr += FLASH_SECTOR_SIZE) {
        if (flash_erase_sector(addr) != 0) {
            return -1;
        }
    }
    return (int)size;
}

const struct fal_flash_dev g_flash_storage_dev = {
    .name       = "onchip",
    .addr       = FLASH_STORAGE_ADDR,
    .len        = FLASH_STORAGE_SIZE,
    .blk_size   = FLASH_SECTOR_SIZE,
    .ops        = { fal_dev_init, fal_dev_read, fal_dev_write, fal_dev_erase },
    .write_gran = 256,
};

/**
 * @brief FlashDB/FAL log çıktısı; "\\n" -> "\\r\\n" çevrilerek UART'a yazılır.
 */
void storage_printf(const char *fmt, ...)
{
    char buf[128];
    char out[sizeof buf * 2];
    size_t o = 0;
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    for (int i = 0; i < n && i < (int)sizeof buf - 1; i++) {
        if (buf[i] == '\n') {
            out[o++] = '\r';           /* terminalde satır başına dön */
        }
        out[o++] = buf[i];
    }
    if (o > 0U) {
        log_write_raw(out, (unsigned)o);
    }
}

/* ======================================================================== */
/*  Kilitleme                                                                 */
/* ======================================================================== */

/** @brief Zamanlayıcı çalışıyorsa veritabanı mutex'ini alır. */
static void db_lock(void)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        xSemaphoreTake(s_mutex, portMAX_DELAY);
    }
}

/** @brief Veritabanı mutex'ini bırakır. */
static void db_unlock(void)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        xSemaphoreGive(s_mutex);
    }
}

/* ======================================================================== */
/*  Yazma işlemleri (yalnızca Storage task'ında veya zamanlayıcıdan önce)    */
/* ======================================================================== */

/**
 * @brief Bir yazma/silme isteğini FlashDB'ye uygular.
 */
static int execute(const storage_req_t *req)
{
    fdb_err_t err;
    struct fdb_blob blob;

    db_lock();
    if (req->is_delete) {
        err = fdb_kv_del(&s_kvdb, req->key);
        if (err == FDB_KV_NAME_ERR) {
            err = FDB_NO_ERR;
        }
    } else {
        err = fdb_kv_set_blob(&s_kvdb, req->key, fdb_blob_make(&blob, req->data, req->len));
    }
    db_unlock();

    if (err == FDB_NO_ERR) {
        return STORAGE_OK;
    }
    log_printf("storage: '%s' %s hatası (%d)", req->key, req->is_delete ? "silme" : "yazma", (int)err);
    return (err == FDB_SAVED_FULL) ? STORAGE_FULL : STORAGE_ERROR;
}

/**
 * @brief Storage task'ı: kuyruktaki istekleri sırayla uygular ve sonucu bildirir.
 */
static void storage_task(void *arg)
{
    storage_req_t *req;

    (void)arg;
    for (;;) {
        if (xQueueReceive(s_queue, &req, portMAX_DELAY) == pdTRUE) {
            int rc = execute(req);
            xTaskNotifyIndexed(req->caller, STORAGE_NOTIFY_INDEX, (uint32_t)rc,
                               eSetValueWithOverwrite);
        }
    }
}

/**
 * @brief İsteği kuyruğa koyar ve sonucu bekler; zamanlayıcıdan önce doğrudan uygular.
 */
static int submit(storage_req_t *req)
{
    uint32_t rc;

    if (!s_ready) {
        return STORAGE_ERROR;
    }
    if (xTaskGetSchedulerState() != taskSCHEDULER_RUNNING || s_queue == NULL) {
        return execute(req);
    }
    req->caller = xTaskGetCurrentTaskHandle();
    xTaskNotifyStateClearIndexed(NULL, STORAGE_NOTIFY_INDEX);
    xQueueSend(s_queue, &req, portMAX_DELAY);
    xTaskNotifyWaitIndexed(STORAGE_NOTIFY_INDEX, 0, 0, &rc, portMAX_DELAY);
    return (int)rc;
}

/* ======================================================================== */
/*  Genel API                                                                 */
/* ======================================================================== */

/**
 * @brief FAL ve KVDB'yi başlatır.
 */
bool storage_init(void)
{
    static struct fdb_default_kv no_defaults = { NULL, 0 };
    uint32_t sec_size = FLASH_SECTOR_SIZE;
    fdb_err_t err;

    s_mutex = xSemaphoreCreateMutex();
    if (fal_init() <= 0) {
        log_printf("storage: FAL başlatılamadı");
        return false;
    }
    fdb_kvdb_control(&s_kvdb, FDB_KVDB_CTRL_SET_SEC_SIZE, &sec_size);
    err = fdb_kvdb_init(&s_kvdb, "kv", "kvdb", &no_defaults, NULL);
    if (err != FDB_NO_ERR) {
        log_printf("storage: KVDB başlatılamadı (%d)", (int)err);
        return false;
    }
    s_ready = true;
    log_printf("storage: KVDB hazır (%u KB)", (unsigned)(FLASH_STORAGE_SIZE / 1024U));
    return true;
}

/**
 * @brief Yazma kuyruğunu ve Storage task'ını oluşturur.
 */
void storage_start_task(void)
{
    s_queue = xQueueCreate(STORAGE_QUEUE_LEN, sizeof(storage_req_t *));
    xTaskCreate(storage_task, "Storage", STORAGE_TASK_STACK, NULL, STORAGE_TASK_PRIO, NULL);
}

/**
 * @brief Değeri okur; gerçek uzunluğu döndürür.
 */
int storage_read(const char *key, void *buf, size_t cap)
{
    struct fdb_kv kv;
    int len = STORAGE_NOT_FOUND;

    if (!s_ready) {
        return STORAGE_NOT_FOUND;
    }
    db_lock();
    if (fdb_kv_get_obj(&s_kvdb, key, &kv) != NULL) {
        size_t n = kv.value_len < cap ? kv.value_len : cap;
        memcpy(buf, (const void *)(FLASH_STORAGE_ADDR + kv.addr.value), n);
        len = (int)kv.value_len;
    }
    db_unlock();
    return len;
}

/**
 * @brief Değerin [offset, offset+len) aralığını kopyalar.
 */
int storage_read_part(const char *key, size_t offset, void *buf, size_t len)
{
    struct fdb_kv kv;
    int n = STORAGE_NOT_FOUND;

    if (!s_ready) {
        return STORAGE_NOT_FOUND;
    }
    db_lock();
    if (fdb_kv_get_obj(&s_kvdb, key, &kv) != NULL) {
        n = 0;
        if (offset < kv.value_len) {
            n = (int)((kv.value_len - offset) < len ? (kv.value_len - offset) : len);
            memcpy(buf, (const void *)(FLASH_STORAGE_ADDR + kv.addr.value + offset), (size_t)n);
        }
    }
    db_unlock();
    return n;
}

/**
 * @brief Değerin uzunluğunu döndürür.
 */
int storage_size(const char *key)
{
    struct fdb_kv kv;
    int len = STORAGE_NOT_FOUND;

    if (!s_ready) {
        return STORAGE_NOT_FOUND;
    }
    db_lock();
    if (fdb_kv_get_obj(&s_kvdb, key, &kv) != NULL) {
        len = (int)kv.value_len;
    }
    db_unlock();
    return len;
}

/**
 * @brief Değeri Storage task'ı üzerinden yazar.
 */
int storage_write(const char *key, const void *data, size_t len)
{
    storage_req_t req = { false, key, data, len, NULL };

    return submit(&req);
}

/**
 * @brief Anahtarı Storage task'ı üzerinden siler.
 */
int storage_delete(const char *key)
{
    storage_req_t req = { true, key, NULL, 0, NULL };

    return submit(&req);
}

/**
 * @brief Öneki eşleşen anahtarları gezer.
 */
void storage_foreach(const char *prefix, storage_iter_fn fn, void *ctx)
{
    static struct fdb_kv_iterator it;     /* büyük yapı: stack yerine statik (mutex altında) */
    const size_t plen = strlen(prefix);
    char name[FDB_KV_NAME_MAX + 1];

    if (!s_ready) {
        return;
    }
    db_lock();
    fdb_kv_iterator_init(&s_kvdb, &it);
    while (fdb_kv_iterate(&s_kvdb, &it)) {
        size_t n = it.curr_kv.name_len < FDB_KV_NAME_MAX ? it.curr_kv.name_len : FDB_KV_NAME_MAX;

        memcpy(name, it.curr_kv.name, n);
        name[n] = '\0';
        if (strncmp(name, prefix, plen) == 0 && !fn(name, it.curr_kv.value_len, ctx)) {
            break;
        }
    }
    db_unlock();
}
