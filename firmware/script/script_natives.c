/**
 * @file    script_natives.c
 * @brief   Script'lere açılan "env" host fonksiyonları (WAMR NativeSymbol tablosu).
 *
 * Bu dosya FreeRTOS'a bağlı değildir: bekleme ve durdurma bilgisi
 * script_natives.h'deki kancalarla alınır. Böylece PC'de WAMR ile test edilebilir.
 */
#include "script/script_natives.h"

#include "gpio/pin_manager.h"
#include "script/script_log.h"

#include <stdio.h>

#define DELAY_SLICE_MS 10U

/**
 * @brief Durdurma isteği varsa "stopped" exception'ı kurar.
 * @return Script devam edebilirse true
 */
static bool check_stop(wasm_exec_env_t env)
{
    if (script_stop_requested()) {
        wasm_runtime_set_exception(wasm_runtime_get_module_inst(env), "stopped");
        return false;
    }
    return true;
}

/** @brief Pin script'e ait değilse "pin not claimed" exception'ı kurar. */
static bool require_claimed(wasm_exec_env_t env, int32_t port, int32_t pin)
{
    if (port < 0 || pin < 0 || pm_owner((uint32_t)port, (uint32_t)pin) != OWNER_SCRIPT) {
        wasm_runtime_set_exception(wasm_runtime_get_module_inst(env), "pin not claimed");
        return false;
    }
    return true;
}

/**
 * @brief pin_claim(port,pin) -> 0 | -1 geçersiz | -2 izin yok | -3 meşgul
 */
static int32_t h_pin_claim(wasm_exec_env_t env, int32_t port, int32_t pin)
{
    char name[5];
    int rc;

    if (!check_stop(env)) {
        return -1;
    }
    if (port < 0 || pin < 0) {
        return PM_ERR_ARG;
    }
    rc = pm_claim((uint32_t)port, (uint32_t)pin, OWNER_SCRIPT);
    if (rc != PM_OK) {
        pm_pin_name((uint32_t)port, (uint32_t)pin, name);
        script_log_printf(LOG_ERROR, "[script] pin_claim %s reddedildi: %s", name,
                          rc == PM_ERR_DENIED ? "izin listesinde değil" :
                          rc == PM_ERR_BUSY   ? "başka bir sahipte" : "geçersiz pin");
    }
    return rc;
}

/** @brief pin_mode(port,pin,mode) -> 0 | -1 (0=in, 1=out PP, 2=in PU, 3=in PD) */
static int32_t h_pin_mode(wasm_exec_env_t env, int32_t port, int32_t pin, int32_t mode)
{
    if (!check_stop(env) || !require_claimed(env, port, pin)) {
        return -1;
    }
    if (mode < 0 || mode > PM_MODE_INPUT_PD) {
        return PM_ERR_ARG;
    }
    return pm_mode((uint32_t)port, (uint32_t)pin, OWNER_SCRIPT, (pm_mode_t)mode);
}

/** @brief pin_write(port,pin,val): BSRR ile yazar. */
static void h_pin_write(wasm_exec_env_t env, int32_t port, int32_t pin, int32_t val)
{
    if (check_stop(env) && require_claimed(env, port, pin)) {
        (void)pm_write((uint32_t)port, (uint32_t)pin, OWNER_SCRIPT, val != 0);
    }
}

/** @brief pin_read(port,pin) -> 0/1: IDR'den okur. */
static int32_t h_pin_read(wasm_exec_env_t env, int32_t port, int32_t pin)
{
    if (!check_stop(env) || !require_claimed(env, port, pin)) {
        return 0;
    }
    return pm_read((uint32_t)port, (uint32_t)pin, OWNER_SCRIPT);
}

/** @brief pin_release(port,pin): pini eski yapılandırmasına döndürür. */
static void h_pin_release(wasm_exec_env_t env, int32_t port, int32_t pin)
{
    if (check_stop(env) && require_claimed(env, port, pin)) {
        (void)pm_release((uint32_t)port, (uint32_t)pin, OWNER_SCRIPT);
    }
}

/** @brief delay_ms(ms): 10 ms'lik dilimlerle bekler, her dilimde durdurmayı kontrol eder. */
static void h_delay_ms(wasm_exec_env_t env, int32_t ms)
{
    uint32_t left = (ms > 0) ? (uint32_t)ms : 0U;

    while (check_stop(env)) {
        if (left == 0U) {
            return;
        }
        const uint32_t d = left < DELAY_SLICE_MS ? left : DELAY_SLICE_MS;
        script_sleep_ms(d);
        left -= d;
    }
}

/** @brief log_str(s): web konsoluna satır yazar. '$' imzası: WAMR adresi doğrular. */
static void h_log_str(wasm_exec_env_t env, const char *s)
{
    if (check_stop(env)) {
        script_log_add(LOG_NORMAL, s);
    }
}

NativeSymbol g_script_natives[] = {
    { "pin_claim",   (void *)h_pin_claim,   "(ii)i",  NULL },
    { "pin_mode",    (void *)h_pin_mode,    "(iii)i", NULL },
    { "pin_write",   (void *)h_pin_write,   "(iii)",  NULL },
    { "pin_read",    (void *)h_pin_read,    "(ii)i",  NULL },
    { "pin_release", (void *)h_pin_release, "(ii)",   NULL },
    { "delay_ms",    (void *)h_delay_ms,    "(i)",    NULL },
    { "log_str",     (void *)h_log_str,     "($)",    NULL },
};

/**
 * @brief Linear memory boyut sınırı kontrolü (64 KB).
 */
bool script_check_memory(wasm_module_inst_t inst, char *err, size_t cap)
{
    wasm_memory_inst_t mem = wasm_runtime_get_default_memory(inst);
    uint64_t bytes;

    if (mem == NULL) {
        return true;                /* belleksiz modül */
    }
    /* WAMR "shrunk memory" ile sayfa boyutunu değiştirebilir: bayt olarak hesapla. */
    bytes = wasm_memory_get_cur_page_count(mem) * (uint64_t)wasm_memory_get_bytes_per_page(mem);
    if (bytes > (uint64_t)SCRIPT_MAX_PAGES * 65536U) {
        snprintf(err, cap, "linear memory %lu KB (en fazla %u KB)",
                 (unsigned long)(bytes / 1024U), (unsigned)(SCRIPT_MAX_PAGES * 64U));
        return false;
    }
    return true;
}

const uint32_t g_script_native_count = sizeof g_script_natives / sizeof g_script_natives[0];
