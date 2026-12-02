/**
 * @file    script_host.c
 * @brief   WAMR entegrasyonu: modül yükleme, "env" host fonksiyonları, ScriptTask.
 */
#include "script/script_host.h"

#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#include "wasm_export.h"

#include "gpio/pin_manager.h"
#include "script/script_log.h"
#include "script/script_natives.h"
#include "script/script_store.h"
#include "sys/log.h"

#define WAMR_POOL_SIZE        (128U * 1024U)
#define WASM_STACK_SIZE       (8U * 1024U)      /* operand/frame stack (havuzdan) */
#define SCRIPT_TASK_STACK     (16U * 1024U / sizeof(StackType_t))
#define SCRIPT_TASK_PRIO      (tskIDLE_PRIORITY + 1U)
#define STOP_TIMEOUT_MS       2000U
#define LOAD_TIMEOUT_MS       5000U
#define ERR_MSG_MAX           96

/* WAMR havuzu ve modül buffer'ı AXI SRAM'de (çalıştırılabilir, sıfırlanmaz). */
static uint8_t s_pool[WAMR_POOL_SIZE] __attribute__((section(".axi_noinit"), aligned(8)));
static uint8_t s_module_buf[SCRIPT_BIN_MAX] __attribute__((section(".axi_noinit"), aligned(8)));

/** @brief Motor durumu (s_lock ile korunur). */
typedef struct {
    bool         running;
    int32_t      id;
    char         name[SCRIPT_NAME_MAX + 1];
    uint8_t      bin_type;
    uint32_t     bin_size;
    TickType_t   start;
    TaskHandle_t waiter;            /* yükleme sonucunu bekleyen task */
    char         error[ERR_MSG_MAX];
} engine_state_t;

static SemaphoreHandle_t s_lock;
static TaskHandle_t      s_task;
static engine_state_t    s_st;
static volatile bool     s_stop_flag;

/* ======================================================================== */
/*  Host fonksiyonlarının motor kancaları (script_natives.h)                  */
/* ======================================================================== */

/** @brief Durdurma isteği var mı? */
bool script_stop_requested(void)
{
    return s_stop_flag;
}

/** @brief ScriptTask'ı uyutur (delay_ms dilimleri için). */
void script_sleep_ms(uint32_t ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms));
}

/* ======================================================================== */
/*  ScriptTask                                                                */
/* ======================================================================== */

/** @brief Yükleme sonucunu (başarı ya da hata mesajı) bekleyen çağırana bildirir. */
static void notify_loaded(const char *error)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (error != NULL) {
        strncpy(s_st.error, error, sizeof s_st.error - 1U);
        s_st.error[sizeof s_st.error - 1U] = '\0';
    } else {
        s_st.error[0] = '\0';
    }
    if (s_st.waiter != NULL) {
        xTaskNotifyGive(s_st.waiter);
        s_st.waiter = NULL;
    }
    xSemaphoreGive(s_lock);
}

/** @brief WAMR exception metnindeki "Exception: " önekini atar. */
static const char *strip_exception(const char *e)
{
    static const char prefix[] = "Exception: ";

    return strncmp(e, prefix, sizeof prefix - 1U) == 0 ? e + sizeof prefix - 1U : e;
}

/**
 * @brief "run" fonksiyonunun imzasını doğrular: () -> i32.
 */
static bool run_signature_ok(wasm_function_inst_t f, wasm_module_inst_t inst)
{
    wasm_valkind_t rt;

    if (wasm_func_get_param_count(f, inst) != 0U || wasm_func_get_result_count(f, inst) != 1U) {
        return false;
    }
    wasm_func_get_result_types(f, inst, &rt);
    return rt == WASM_I32;
}

/**
 * @brief Modülü yükler, örnekler ve "run"ı çağırır; her durumda kaynakları temizler.
 */
static void execute_script(void)
{
    char err[ERR_MSG_MAX] = "";
    char pins[64];
    wasm_module_t       module = NULL;
    wasm_module_inst_t  inst = NULL;
    wasm_exec_env_t     env = NULL;
    wasm_function_inst_t run;
    InstantiationArgs   args = { WASM_STACK_SIZE, 0, SCRIPT_MAX_PAGES };
    uint32_t argv[2] = { 0, 0 };

    module = wasm_runtime_load(s_module_buf, s_st.bin_size, err, sizeof err);
    if (module != NULL) {
        inst = wasm_runtime_instantiate_ex(module, &args, err, sizeof err);
    }
    if (inst != NULL && !script_check_memory(inst, err, sizeof err)) {
        wasm_runtime_deinstantiate(inst);
        inst = NULL;
    }
    if (inst != NULL) {
        run = wasm_runtime_lookup_function(inst, "run");
        if (run == NULL || !run_signature_ok(run, inst)) {
            snprintf(err, sizeof err, "export \"run\" () -> i32 bulunamadı");
        } else {
            env = wasm_runtime_create_exec_env(inst, WASM_STACK_SIZE);
            if (env == NULL) {
                snprintf(err, sizeof err, "exec env oluşturulamadı (bellek)");
            }
        }
    }

    if (env == NULL) {
        script_log_printf(LOG_ERROR, "[script] yükleme hatası: %s", err);
        notify_loaded(err[0] ? err : "Modül yüklenemedi");
    } else {
        script_log_printf(LOG_SYSTEM, "[script] '%s' yüklendi (%s, %lu B)", s_st.name,
                          script_bin_name(s_st.bin_type), (unsigned long)s_st.bin_size);
        notify_loaded(NULL);

        if (wasm_runtime_call_wasm(env, run, 0, argv)) {
            const int32_t rc = (int32_t)argv[0];
            script_log_printf(rc < 0 ? LOG_ERROR : LOG_SYSTEM, "[script] bitti (dönüş %ld)", (long)rc);
        } else {
            const char *e = wasm_runtime_get_exception(inst);
            script_log_printf(LOG_ERROR, "[script] exception: %s", e ? strip_exception(e) : "?");
        }
    }

    if (pm_release_all(OWNER_SCRIPT, pins, sizeof pins) > 0U) {
        script_log_printf(LOG_SYSTEM, "[script] pinler serbest bırakıldı (%s)", pins);
    }
    if (env != NULL)    { wasm_runtime_destroy_exec_env(env); }
    if (inst != NULL)   { wasm_runtime_deinstantiate(inst); }
    if (module != NULL) { wasm_runtime_unload(module); }
}

/**
 * @brief ScriptTask: WAMR'ı başlatır, çalıştırma isteklerini bekler.
 */
static void script_task(void *arg)
{
    RuntimeInitArgs init;

    (void)arg;
    memset(&init, 0, sizeof init);
    init.mem_alloc_type = Alloc_With_Pool;
    init.mem_alloc_option.pool.heap_buf  = s_pool;
    init.mem_alloc_option.pool.heap_size = sizeof s_pool;
    init.native_module_name = "env";
    init.native_symbols     = g_script_natives;
    init.n_native_symbols   = g_script_native_count;
    if (!wasm_runtime_full_init(&init)) {
        log_printf("script: WAMR başlatılamadı");
        vTaskSuspend(NULL);
    }
    log_printf("script: WAMR hazır (havuz %u KB)", (unsigned)(WAMR_POOL_SIZE / 1024U));

    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        execute_script();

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
    xTaskCreate(script_task, "ScriptTask", SCRIPT_TASK_STACK, NULL, SCRIPT_TASK_PRIO, &s_task);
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
 * @brief Script'i başlatır ve yükleme sonucunu bekler.
 */
app_err_t script_engine_run(int32_t id)
{
    static char err_copy[ERR_MSG_MAX + 32];
    script_meta_t meta;
    int len;

    if (!script_store_get(id, &meta)) {
        return APP_ERR(404, "Script bulunamadı");
    }
    if (meta.bin_type == SCRIPT_BIN_NONE) {
        return APP_ERR(400, "Derlenmiş modül yok");
    }
    script_engine_stop();
    if (!wait_idle(STOP_TIMEOUT_MS)) {
        return APP_ERR(409, "Çalışan script durdurulamadı (host çağrısı yapmıyor)");
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_st.running) {                       /* araya başka bir çalıştırma girdi */
        xSemaphoreGive(s_lock);
        return APP_ERR(409, "Başka bir script başlatıldı");
    }
    len = script_store_read_bin(id, s_module_buf, sizeof s_module_buf);
    if (len <= 0) {
        xSemaphoreGive(s_lock);
        return APP_ERR(500, "Modül okunamadı");
    }
    s_st.running  = true;
    s_st.id       = id;
    s_st.bin_type = meta.bin_type;
    s_st.bin_size = (uint32_t)len;
    s_st.start    = xTaskGetTickCount();
    s_st.waiter   = xTaskGetCurrentTaskHandle();
    strcpy(s_st.name, meta.name);
    s_stop_flag = false;
    xSemaphoreGive(s_lock);

    (void)ulTaskNotifyTake(pdTRUE, 0);       /* eski bildirimi temizle */
    xTaskNotifyGive(s_task);
    if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(LOAD_TIMEOUT_MS)) == 0U) {
        return APP_ERR(504, "Modül yükleme zaman aşımı");
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_st.error[0] != '\0') {
        snprintf(err_copy, sizeof err_copy, "Modül yüklenemedi: %s", s_st.error);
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
