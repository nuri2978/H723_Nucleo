/**
 * @file    script_host.c
 * @brief   Lua script motoru: ScriptTask, çalıştır/durdur, autorun.
 *
 * Script'in kaynak kodu flash'tan parça parça okunarak doğrudan derlenir
 * (kartta ayrı bir derleme adımı yoktur). Sözdizimi hatası çalıştırma isteğine
 * hata olarak döner; çalışma anı hataları ve sonuç web konsoluna yazılır.
 */
#include "script/script_host.h"

#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#include "drivers/rng.h"
#include "gpio/pin_manager.h"
#include "script/lua_api.h"
#include "script/periph.h"
#include "script/script_log.h"
#include "script/script_store.h"
#include "sys/log.h"

#define SCRIPT_MEM_LIMIT      (96U * 1024U)     /* Lua heap sınırı (newlib heap, AXI) */
#define SCRIPT_TASK_STACK     (20U * 1024U / sizeof(StackType_t))
#define SCRIPT_TASK_PRIO      (tskIDLE_PRIORITY + 1U)
#define SRC_CHUNK             256U
#define STOP_TIMEOUT_MS       2000U
#define LOAD_TIMEOUT_MS       5000U
#define ERR_MSG_MAX           160

/** @brief Motor durumu (s_lock ile korunur). */
typedef struct {
    bool         running;
    int32_t      id;
    char         name[SCRIPT_NAME_MAX + 1];
    TickType_t   start;
    TaskHandle_t waiter;            /* derleme sonucunu bekleyen task */
    char         error[ERR_MSG_MAX];
} engine_state_t;

/** @brief Kaynak kod okuyucu bağlamı. */
typedef struct {
    int32_t id;
    size_t  offset;
    char    buf[SRC_CHUNK];
} src_reader_t;

static SemaphoreHandle_t s_lock;
static TaskHandle_t      s_task;
static engine_state_t    s_st;
static volatile bool     s_stop_flag;

/* ======================================================================== */
/*  lua_api.h kancaları                                                       */
/* ======================================================================== */

/** @brief Durdurma isteği var mı? */
bool script_stop_requested(void)
{
    return s_stop_flag;
}

/** @brief ScriptTask'ı uyutur. */
void script_sleep_ms(uint32_t ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms));
}

/** @brief Açılıştan beri ms. */
uint32_t script_uptime_ms(void)
{
    return (uint32_t)(xTaskGetTickCount() * (1000U / configTICK_RATE_HZ));
}

/** @brief Lua hash tohumu. */
unsigned int h723_lua_seed(void)
{
    return (unsigned int)rng_u32();
}

/* ======================================================================== */
/*  ScriptTask                                                                */
/* ======================================================================== */

/** @brief Kaynak kodu flash'tan 256 baytlık parçalarla verir. */
static const char *src_read(void *ctx, size_t *len)
{
    src_reader_t *r = ctx;
    const int n = script_store_read_src(r->id, r->offset, r->buf, sizeof r->buf);

    if (n <= 0) {
        *len = 0;
        return NULL;
    }
    r->offset += (size_t)n;
    *len = (size_t)n;
    return r->buf;
}

/** @brief Derleme sonucunu (başarı ya da hata mesajı) bekleyen çağırana bildirir. */
static void notify_loaded(const char *error)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    snprintf(s_st.error, sizeof s_st.error, "%s", error != NULL ? error : "");
    if (s_st.waiter != NULL) {
        xTaskNotifyGive(s_st.waiter);
        s_st.waiter = NULL;
    }
    xSemaphoreGive(s_lock);
}

/** @brief Çalıştırma sonucunu web konsoluna yazar. */
static void log_result(lua_run_result_t r, const char *err, int64_t ret)
{
    switch (r) {
    case LUA_RUN_OK:
        script_log_printf(ret < 0 ? LOG_ERROR : LOG_SYSTEM, "[script] bitti (dönüş %ld)", (long)ret);
        break;
    case LUA_RUN_STOPPED:
        script_log_add(LOG_ERROR, "[script] durduruldu");
        break;
    case LUA_RUN_NOMEM:
        script_log_printf(LOG_ERROR, "[script] bellek sınırı (%u KB) aşıldı",
                          (unsigned)(SCRIPT_MEM_LIMIT / 1024U));
        break;
    default:
        script_log_add(LOG_ERROR, "[script] hata:");
        script_log_add(LOG_ERROR, err);
        break;
    }
}

/**
 * @brief Script'i derler ve çalıştırır; her durumda pinleri ve belleği bırakır.
 */
static void execute_script(int32_t id, const char *name)
{
    static char err[ERR_MSG_MAX];
    src_reader_t *reader = pvPortMalloc(sizeof *reader);
    char pins[64];
    int64_t ret = 0;
    lua_State *L = (reader != NULL) ? lua_api_new(SCRIPT_MEM_LIMIT) : NULL;
    lua_run_result_t r;

    if (L == NULL) {
        notify_loaded("Lua başlatılamadı (bellek)");
        vPortFree(reader);
        return;
    }
    reader->id = id;
    reader->offset = 0;
    r = lua_api_load(L, src_read, reader, name, err, sizeof err);
    vPortFree(reader);

    if (r != LUA_RUN_OK) {
        script_log_add(LOG_ERROR, "[script] sözdizimi hatası:");
        script_log_add(LOG_ERROR, err);
        notify_loaded(err);
    } else {
        script_log_printf(LOG_SYSTEM, "[script] '%s' başladı", name);
        notify_loaded(NULL);
        r = lua_api_run(L, err, sizeof err, &ret);
        log_result(r, err, ret);
    }

    periph_release_all();               /* önce çevre birimleri, sonra pinler */
    if (pm_release_all(OWNER_SCRIPT, pins, sizeof pins) > 0U) {
        script_log_printf(LOG_SYSTEM, "[script] pinler serbest bırakıldı (%s)", pins);
    }
    lua_api_close(L);
}

/**
 * @brief ScriptTask: çalıştırma isteklerini bekler.
 */
static void script_task(void *arg)
{
    (void)arg;
    log_printf("script: Lua hazır (bellek sınırı %u KB)", (unsigned)(SCRIPT_MEM_LIMIT / 1024U));

    for (;;) {
        char name[SCRIPT_NAME_MAX + 1];
        int32_t id;

        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        xSemaphoreTake(s_lock, portMAX_DELAY);
        id = s_st.id;
        strcpy(name, s_st.name);
        xSemaphoreGive(s_lock);

        execute_script(id, name);

        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_st.running = false;
        s_st.id = -1;
        xSemaphoreGive(s_lock);
        s_stop_flag = false;
    }
}

/* ======================================================================== */
/*  Genel API                                                                 */
/* ======================================================================== */

/** @brief Kilidi ve ScriptTask'ı oluşturur. */
void script_engine_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    s_st.id = -1;
    if (xTaskCreate(script_task, "ScriptTask", SCRIPT_TASK_STACK, NULL, SCRIPT_TASK_PRIO, &s_task) != pdPASS) {
        s_task = NULL;
        log_printf("script: HATA, ScriptTask oluşturulamadı (heap %u B boş)", (unsigned)xPortGetFreeHeapSize());
    }
}

/** @brief Çalışan script bitene kadar (en fazla timeout) bekler. */
static bool wait_idle(uint32_t timeout_ms)
{
    for (uint32_t t = 0; t < timeout_ms; t += 10U) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        const bool running = s_st.running;
        xSemaphoreGive(s_lock);
        if (!running) {
            return true;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return false;
}

/** @brief Durdurma isteği. */
void script_engine_stop(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_st.running) {
        s_stop_flag = true;
    }
    xSemaphoreGive(s_lock);
}

/**
 * @brief Script'i başlatır ve derleme sonucunu bekler.
 *        Sözdizimi hatası varsa satır numaralı mesajla döner.
 */
app_err_t script_engine_run(int32_t id)
{
    static char err_copy[ERR_MSG_MAX + 32];
    script_meta_t meta;

    if (s_task == NULL) {
        return APP_ERR(500, "ScriptTask oluşturulamadı (bellek)");
    }
    if (!script_store_get(id, &meta)) {
        return APP_ERR(404, "Script bulunamadı");
    }
    if (meta.src_size == 0U) {
        return APP_ERR(400, "Kod boş");
    }
    script_engine_stop();
    if (!wait_idle(STOP_TIMEOUT_MS)) {
        return APP_ERR(409, "Çalışan script durdurulamadı");
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_st.running) {                       /* araya başka bir çalıştırma girdi */
        xSemaphoreGive(s_lock);
        return APP_ERR(409, "Başka bir script başlatıldı");
    }
    s_st.running = true;
    s_st.id      = id;
    s_st.start   = xTaskGetTickCount();
    s_st.waiter  = xTaskGetCurrentTaskHandle();
    strcpy(s_st.name, meta.name);
    s_stop_flag = false;
    xSemaphoreGive(s_lock);

    (void)ulTaskNotifyTake(pdTRUE, 0);       /* eski bildirimi temizle */
    xTaskNotifyGive(s_task);
    if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(LOAD_TIMEOUT_MS)) == 0U) {
        return APP_ERR(504, "Script derleme zaman aşımı");
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_st.error[0] != '\0') {
        snprintf(err_copy, sizeof err_copy, "Sözdizimi hatası: %s", s_st.error);
        xSemaphoreGive(s_lock);
        return APP_ERR(400, err_copy);
    }
    xSemaphoreGive(s_lock);
    return APP_OK;
}

/** @brief Durum kopyası. */
void script_engine_status(script_status_t *st)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    st->running = s_st.running;
    st->id      = s_st.id;
    strcpy(st->name, s_st.name);
    st->elapsed_s = s_st.running ? (xTaskGetTickCount() - s_st.start) / configTICK_RATE_HZ : 0U;
    xSemaphoreGive(s_lock);
}

/** @brief Autorun script'ini başlatır. */
void script_engine_autorun(void)
{
    int32_t id;
    app_err_t err;

    if (!script_store_find_autorun(&id)) {
        return;
    }
    err = script_engine_run(id);
    log_printf("script: autorun #%ld %s", (long)id, app_ok(err) ? "başlatıldı" : err.msg);
}
