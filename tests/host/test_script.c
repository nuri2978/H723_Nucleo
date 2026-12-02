/**
 * @file    test_script.c
 * @brief   WAMR + script_natives.c entegrasyon testi (PC, Linux).
 *
 * Pin yöneticisi ve log halkası sahte (fake) gerçekleştirimlerle değiştirilir;
 * host fonksiyonlarının imzaları, exception yolları ve bellek sınırı sınanır.
 */
#include <stdlib.h>

#include "test_main.h"
#include "gpio/pin_manager.h"
#include "script/script_log.h"
#include "script/script_natives.h"
#include "wasm_export.h"

/* ---------------- Sahte pin yöneticisi ------------------------------------ */
static pm_owner_t g_owner[8][16];
static int        g_level[8][16];
static int        g_writes;

bool pm_is_allowed(uint32_t port, uint32_t pin) { return !(port == 0 && pin == 1); }
pm_owner_t pm_owner(uint32_t port, uint32_t pin) { return (port < 8 && pin < 16) ? g_owner[port][pin] : OWNER_NONE; }
int pm_claim(uint32_t port, uint32_t pin, pm_owner_t o)
{
    if (port >= 8 || pin >= 16) return PM_ERR_ARG;
    if (!pm_is_allowed(port, pin)) return PM_ERR_DENIED;
    g_owner[port][pin] = o;
    return PM_OK;
}
int pm_release(uint32_t port, uint32_t pin, pm_owner_t o) { (void)o; g_owner[port][pin] = OWNER_NONE; return PM_OK; }
int pm_mode(uint32_t port, uint32_t pin, pm_owner_t o, pm_mode_t m) { (void)port; (void)pin; (void)o; (void)m; return PM_OK; }
int pm_write(uint32_t port, uint32_t pin, pm_owner_t o, bool v) { (void)o; g_level[port][pin] = v; g_writes++; return PM_OK; }
static int g_btn_reads;   /* button_toggle için: belirli okumalarda B1 "basılı" */
int pm_read(uint32_t port, uint32_t pin, pm_owner_t o)
{
    (void)o;
    if (port == 2 && pin == 13) {
        g_btn_reads++;
        return (g_btn_reads % 20) >= 10;   /* 10 okuma bırakılı, 10 okuma basılı */
    }
    return 0;
}
void pm_pin_name(uint32_t port, uint32_t pin, char out[5]) { snprintf(out, 5, "P%c%u", 'A' + port, pin); }

/* ---------------- Sahte log ve motor kancaları ---------------------------- */
static char g_log[8][SCRIPT_LOG_TEXT_MAX];
static int  g_log_n;
static int  g_delays, g_stop_after = 1000000;

void script_log_add(script_log_class_t c, const char *t) { (void)c; if (g_log_n < 8) snprintf(g_log[g_log_n++], SCRIPT_LOG_TEXT_MAX, "%s", t); }
void script_log_printf(script_log_class_t c, const char *f, ...) { (void)c; (void)f; }
bool script_stop_requested(void) { return g_delays >= g_stop_after; }
void script_sleep_ms(uint32_t ms) { (void)ms; g_delays++; }

static uint8_t g_pool[256 * 1024];

/** @brief Dosyayı belleğe okur. */
static uint8_t *load_file(const char *path, uint32_t *size)
{
    FILE *f = fopen(path, "rb");
    uint8_t *buf;
    long n;

    if (!f) { printf("dosya yok: %s\n", path); exit(2); }
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    buf = malloc((size_t)n);
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { exit(2); }
    fclose(f);
    *size = (uint32_t)n;
    return buf;
}

/** @brief Test durumunu sıfırlar. */
static void reset_state(int stop_after)
{
    memset(g_owner, 0, sizeof g_owner);
    g_writes = g_delays = g_log_n = g_btn_reads = 0;
    g_stop_after = stop_after;
}

/**
 * @brief Modülü firmware ile aynı parametrelerle çalıştırır.
 * @param[out] exc  Exception metni ("" yoksa)
 * @return run() dönüş değeri; yükleme/örnekleme hatasında INT32_MIN
 */
static int32_t run_module(const char *path, char *exc, size_t cap)
{
    char err[128] = "";
    uint32_t size, argv[2] = { 0, 0 };
    uint8_t *buf = load_file(path, &size);
    wasm_module_t m = wasm_runtime_load(buf, size, err, sizeof err);
    InstantiationArgs args = { 8 * 1024, 0, 1 };
    wasm_module_inst_t inst = m ? wasm_runtime_instantiate_ex(m, &args, err, sizeof err) : NULL;
    int32_t ret = INT32_MIN;

    exc[0] = '\0';
    if (inst && !script_check_memory(inst, err, sizeof err)) {
        wasm_runtime_deinstantiate(inst);
        inst = NULL;
    }
    if (inst) {
        wasm_function_inst_t f = wasm_runtime_lookup_function(inst, "run");
        wasm_exec_env_t env = wasm_runtime_create_exec_env(inst, 8 * 1024);
        if (wasm_runtime_call_wasm(env, f, 0, argv)) {
            ret = (int32_t)argv[0];
        } else {
            snprintf(exc, cap, "%s", wasm_runtime_get_exception(inst));
            ret = 0;
        }
        wasm_runtime_destroy_exec_env(env);
        wasm_runtime_deinstantiate(inst);
    } else {
        snprintf(exc, cap, "LOAD: %s", err);
    }
    if (m) wasm_runtime_unload(m);
    free(buf);
    return ret;
}

/** @brief Test giriş noktası. */
int main(void)
{
    RuntimeInitArgs init;
    char exc[160];

    memset(&init, 0, sizeof init);
    init.mem_alloc_type = Alloc_With_Pool;
    init.mem_alloc_option.pool.heap_buf = g_pool;
    init.mem_alloc_option.pool.heap_size = sizeof g_pool;
    init.native_module_name = "env";
    init.native_symbols = g_script_natives;
    init.n_native_symbols = g_script_native_count;
    CHECK(wasm_runtime_full_init(&init));

    /* blink: pinleri alır, yazar; delay_ms(500) = 50 dilim, ~6. turda durdurulur */
    reset_state(300);
    run_module(WASM_DIR "/blink.wasm", exc, sizeof exc);
    CHECK_STR(exc, "Exception: stopped");
    CHECK(g_owner[1][14] == OWNER_SCRIPT && g_owner[2][13] == OWNER_SCRIPT);
    CHECK(g_writes >= 5);
    CHECK(g_log_n == 1 && strcmp(g_log[0], "blink basladi") == 0);

    /* led_toggle: LD2 (PE1) alınır ve yazılır; 50 dilim (500 ms) x 4 tur sonra durdurulur */
    reset_state(200);
    run_module(WASM_DIR "/led_toggle.wasm", exc, sizeof exc);
    CHECK_STR(exc, "Exception: stopped");
    CHECK(g_owner[4][1] == OWNER_SCRIPT);
    CHECK(g_writes >= 4);
    CHECK(g_log_n == 1 && strcmp(g_log[0], "LD2 toggle basladi") == 0);

    /* button_toggle: her basılma kenarında LD3 ters çevrilir */
    reset_state(120);
    run_module(WASM_DIR "/button_toggle.wasm", exc, sizeof exc);
    CHECK_STR(exc, "Exception: stopped");
    CHECK(g_owner[1][14] == OWNER_SCRIPT && g_owner[2][13] == OWNER_SCRIPT);
    CHECK(g_log_n >= 3 && strcmp(g_log[1], "LD3 ON") == 0 && strcmp(g_log[2], "LD3 OFF") == 0);

    /* sahiplenilmemiş pin */
    reset_state(1000);
    run_module(WASM_DIR "/unclaimed.wasm", exc, sizeof exc);
    CHECK_STR(exc, "Exception: pin not claimed");
    CHECK(g_writes == 0);

    /* izin dışı pin reddi + negatif dönüş */
    reset_state(1000);
    CHECK(run_module(WASM_DIR "/retval.wasm", exc, sizeof exc) == -5);
    CHECK_STR(exc, "");

    /* 2 sayfa isteyen modül 1 sayfa sınırında reddedilmeli */
    reset_state(1000);
    run_module(WASM_DIR "/bigmem.wasm", exc, sizeof exc);
    CHECK(strncmp(exc, "LOAD: ", 6) == 0);
    printf("  bigmem: %s\n", exc);

    wasm_runtime_destroy();
    return TEST_RESULT();
}
