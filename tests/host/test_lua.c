/**
 * @file    test_lua.c
 * @brief   Lua script ortamı testi (PC): gerçek Lua çekirdeği + lua_api.c,
 *          sahte pin yöneticisi ve log. Örnek script'ler (script/ dizinindeki .lua dosyaları) çalıştırılır.
 */
#include <stdlib.h>

#include "test_main.h"
#include "gpio/pin_manager.h"
#include "script/lua_api.h"
#include "script/script_log.h"

/* ---------------- Sahte pin yöneticisi ------------------------------------ */
static pm_owner_t g_owner[8][16];
static int        g_level[8][16];
static int        g_writes, g_toggles, g_btn_reads;

bool pm_is_allowed(uint32_t port, uint32_t pin) { return !(port == 0 && pin == 1); }
pm_owner_t pm_owner(uint32_t port, uint32_t pin) { return g_owner[port][pin]; }
int pm_claim(uint32_t port, uint32_t pin, pm_owner_t o)
{
    if (!pm_is_allowed(port, pin)) return PM_ERR_DENIED;
    if (g_owner[port][pin] != OWNER_NONE && g_owner[port][pin] != o) return PM_ERR_BUSY;
    g_owner[port][pin] = o;
    return PM_OK;
}
int pm_release(uint32_t port, uint32_t pin, pm_owner_t o) { (void)o; g_owner[port][pin] = OWNER_NONE; return PM_OK; }
int pm_mode(uint32_t port, uint32_t pin, pm_owner_t o, pm_mode_t m) { (void)port; (void)pin; (void)o; (void)m; return PM_OK; }
int pm_write(uint32_t port, uint32_t pin, pm_owner_t o, bool v) { (void)o; g_level[port][pin] = v; g_writes++; return PM_OK; }
int pm_toggle(uint32_t port, uint32_t pin, pm_owner_t o) { (void)o; g_level[port][pin] ^= 1; g_toggles++; return PM_OK; }
int pm_read(uint32_t port, uint32_t pin, pm_owner_t o)
{
    (void)o;
    if (port == 2 && pin == 13) {                  /* B1: 10 okuma bırakılı, 10 okuma basılı */
        return (g_btn_reads++ % 20) >= 10;
    }
    return g_level[port][pin];
}
void pm_pin_name(uint32_t port, uint32_t pin, char out[5]) { snprintf(out, 5, "P%c%u", 'A' + port, pin); }

/* ---------------- Sahte log ve platform kancaları ------------------------- */
static char g_log[16][SCRIPT_LOG_TEXT_MAX];
static int  g_log_n;
static int  g_sleeps, g_stop_after;
static uint32_t g_ms;

void script_log_add(script_log_class_t c, const char *t) { (void)c; if (g_log_n < 16) snprintf(g_log[g_log_n++], SCRIPT_LOG_TEXT_MAX, "%s", t); }
bool script_stop_requested(void) { return g_stop_after >= 0 && g_sleeps >= g_stop_after; }
void script_sleep_ms(uint32_t ms) { g_ms += ms; g_sleeps++; }
uint32_t script_uptime_ms(void) { return g_ms; }
unsigned int h723_lua_seed(void) { return 12345U; }

/** @brief Test durumunu sıfırlar; stop_after: kaç uykudan sonra durdurulsun (-1: hiç). */
static void reset_state(int stop_after)
{
    memset(g_owner, 0, sizeof g_owner);
    memset(g_level, 0, sizeof g_level);
    g_writes = g_toggles = g_btn_reads = g_log_n = g_sleeps = 0;
    g_ms = 0;
    g_stop_after = stop_after;
}

/** @brief Bellekteki metni tek parça veren okuyucu. */
typedef struct { const char *src; bool done; } mem_reader_t;

/** @brief lua_api_reader_fn uyarlaması. */
static const char *mem_read(void *ctx, size_t *len)
{
    mem_reader_t *r = ctx;
    if (r->done) { *len = 0; return NULL; }
    r->done = true;
    *len = strlen(r->src);
    return r->src;
}

/** @brief Kaynağı derleyip çalıştırır. */
static lua_run_result_t run_src(const char *src, char *err, size_t cap, size_t mem)
{
    mem_reader_t r = { src, false };
    lua_State *L = lua_api_new(mem);
    int64_t ret;
    lua_run_result_t res;

    err[0] = '\0';
    res = lua_api_load(L, mem_read, &r, "test", err, cap);
    if (res == LUA_RUN_OK) {
        res = lua_api_run(L, err, cap, &ret);
    }
    lua_api_close(L);
    return res;
}

/** @brief Dosyayı okuyup çalıştırır. */
static lua_run_result_t run_file(const char *path, char *err, size_t cap)
{
    static char buf[8192];
    FILE *f = fopen(path, "rb");
    size_t n;

    if (!f) { printf("dosya yok: %s\n", path); exit(2); }
    n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = '\0';
    return run_src(buf, err, cap, 96 * 1024);
}

/** @brief Test giriş noktası. */
int main(void)
{
    char err[200];

    /* led_toggle.lua: PE1 alınır, her 500 ms ters çevrilir, durdurulur */
    reset_state(200);                                   /* 200 x 10 ms = 4 tur */
    CHECK(run_file(SCRIPT_DIR "/led_toggle.lua", err, sizeof err) == LUA_RUN_STOPPED);
    CHECK(g_owner[4][1] == OWNER_SCRIPT && g_toggles == 4);
    CHECK(g_log_n == 1 && strcmp(g_log[0], "LD2 toggle basladi") == 0);

    /* button_toggle.lua: basılma kenarlarında LD3 değişir */
    reset_state(120);
    CHECK(run_file(SCRIPT_DIR "/button_toggle.lua", err, sizeof err) == LUA_RUN_STOPPED);
    CHECK(g_owner[1][14] == OWNER_SCRIPT && g_owner[2][13] == OWNER_SCRIPT);
    CHECK(g_log_n >= 3 && strcmp(g_log[1], "LD3 ON") == 0 && strcmp(g_log[2], "LD3 OFF") == 0);

    /* blink.lua: string.format, millis, tamsayı bölme */
    reset_state(5000);
    CHECK(run_file(SCRIPT_DIR "/blink.lua", err, sizeof err) == LUA_RUN_STOPPED);
    CHECK(g_log_n >= 2 && strncmp(g_log[1], "10 yanis, ", 10) == 0);

    /* Sonsuz döngü (API çağrısı yok) kanca ile durdurulur */
    reset_state(0);
    CHECK(run_src("local x = 0 while true do x = x + 1 end", err, sizeof err, 96 * 1024) == LUA_RUN_STOPPED);

    /* Sahiplenilmemiş pin: satır numaralı hata */
    reset_state(-1);
    CHECK(run_src("pin_write(\"PB14\", 1)", err, sizeof err, 96 * 1024) == LUA_RUN_ERROR);
    CHECK(strstr(err, "test:1:") != NULL && strstr(err, "pin not claimed: PB14") != NULL);

    /* İzin listesi dışı pin: false, sebep */
    reset_state(-1);
    CHECK(run_src("local ok, why = pin_claim(PORT_A, 1) assert(ok == false and why) return 7",
                  err, sizeof err, 96 * 1024) == LUA_RUN_OK);

    /* Geçersiz pin adı ve sözdizimi hatası */
    reset_state(-1);
    CHECK(run_src("pin_claim(\"PZ3\")", err, sizeof err, 96 * 1024) == LUA_RUN_ERROR);
    CHECK(strstr(err, "geçersiz pin adı") != NULL);
    CHECK(run_src("while true do", err, sizeof err, 96 * 1024) == LUA_RUN_SYNTAX);
    CHECK(strstr(err, "test:1:") != NULL);

    /* Bellek sınırı: büyük tablo -> NOMEM, süreç çökmez */
    reset_state(-1);
    CHECK(run_src("local t = {} for i = 1, 1e6 do t[i] = i end", err, sizeof err, 64 * 1024) == LUA_RUN_NOMEM);
    printf("  bellek tepe: %zu B\n", lua_api_mem_peak());

    /* Güvenlik: dosya/bytecode yükleyiciler kapalı */
    reset_state(-1);
    CHECK(run_src("assert(load == nil and dofile == nil and io == nil and os == nil)", err, sizeof err, 96 * 1024) == LUA_RUN_OK);

    return TEST_RESULT();
}
