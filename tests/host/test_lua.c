/**
 * @file    test_lua.c
 * @brief   Lua script ortamı testi (PC): gerçek Lua çekirdeği + lua_api.c,
 *          sahte pin yöneticisi ve log. Örnek script'ler (script/ dizinindeki .lua dosyaları) çalıştırılır.
 */
#include <stdlib.h>

#include "test_main.h"
#include "gpio/pin_manager.h"
#include "script/lua_api.h"
#include "script/periph.h"
#include "script/pinmap.h"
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

/* ---------------- Sahte çevre birimleri ----------------------------------- */
/* I2C: 0x48'de 4 register'lı cihaz; SPI: gönderileni +1 döndürür; UART: yazılan geri okunur */
static uint8_t g_i2c_reg[4] = { 0x11, 0x22, 0x33, 0x44 };
static uint8_t g_i2c_last[8];
static size_t  g_i2c_last_n;
static uint8_t g_uart_ring[64];
static size_t  g_uart_n;
static uint32_t g_pwm_duty, g_pwm_hz;
static uint16_t g_dac;

const char *periph_err_str(periph_err_t e) { return e == PERIPH_ERR_NACK ? "cihaz cevap vermedi (NACK)" : "hata"; }
uint32_t periph_vdda_mv(void) { return 3300; }
periph_err_t periph_adc_read(pin_ref_t p, uint16_t *raw) { if (p.port == 0 && p.pin == 3) { *raw = 2048; return PERIPH_OK; } return PERIPH_ERR_NOFUNC; }
periph_err_t periph_dac_write(pin_ref_t p, uint16_t v) { (void)p; g_dac = v; return PERIPH_OK; }
periph_err_t periph_pwm_start(pin_ref_t p, uint32_t hz, uint32_t d, uint8_t *t) { (void)p; g_pwm_hz = hz; g_pwm_duty = d; *t = 12; return PERIPH_OK; }
periph_err_t periph_pwm_duty(pin_ref_t p, uint32_t d) { (void)p; g_pwm_duty = d; return PERIPH_OK; }
periph_err_t periph_pwm_stop(pin_ref_t p) { (void)p; g_pwm_hz = 0; return PERIPH_OK; }
periph_err_t periph_i2c_open(pin_ref_t a, pin_ref_t b, uint32_t k, uint8_t *i, uint32_t *ak) { (void)a; (void)b; *i = 1; *ak = k; return PERIPH_OK; }
periph_err_t periph_i2c_write(uint8_t i, uint8_t a, const uint8_t *d, size_t n) { (void)i; if (a != 0x48) return PERIPH_ERR_NACK; memcpy(g_i2c_last, d, n); g_i2c_last_n = n; return PERIPH_OK; }
periph_err_t periph_i2c_read(uint8_t i, uint8_t a, uint8_t *d, size_t n) { (void)i; if (a != 0x48) return PERIPH_ERR_NACK; memcpy(d, g_i2c_reg, n); return PERIPH_OK; }
periph_err_t periph_i2c_read_reg(uint8_t i, uint8_t a, uint8_t r, uint8_t *d, size_t n) { (void)i; if (a != 0x48) return PERIPH_ERR_NACK; memcpy(d, g_i2c_reg + r, n); return PERIPH_OK; }
periph_err_t periph_i2c_write_reg(uint8_t i, uint8_t a, uint8_t r, const uint8_t *d, size_t n) { (void)i; (void)a; memcpy(g_i2c_reg + r, d, n); return PERIPH_OK; }
bool periph_i2c_probe(uint8_t i, uint8_t a) { (void)i; return a == 0x48 || a == 0x68; }
void periph_i2c_close(uint8_t i) { (void)i; }
periph_err_t periph_spi_open(pin_ref_t a, pin_ref_t b, pin_ref_t c, uint32_t hz, uint8_t m, uint8_t *i, uint32_t *ah) { (void)a; (void)b; (void)c; (void)m; *i = 1; *ah = hz; return PERIPH_OK; }
periph_err_t periph_spi_transfer(uint8_t i, const uint8_t *tx, uint8_t *rx, size_t n) { (void)i; for (size_t k = 0; k < n; k++) if (rx) rx[k] = (uint8_t)((tx ? tx[k] : 0xFF) + 1); return PERIPH_OK; }
void periph_spi_close(uint8_t i) { (void)i; }
periph_err_t periph_uart_open(pin_ref_t a, pin_ref_t b, uint32_t baud, uint8_t *i) { (void)a; (void)b; (void)baud; *i = 2; g_uart_n = 0; return PERIPH_OK; }
periph_err_t periph_uart_write(uint8_t i, const uint8_t *d, size_t n) { (void)i; if (n > sizeof g_uart_ring - g_uart_n) n = sizeof g_uart_ring - g_uart_n; memcpy(g_uart_ring + g_uart_n, d, n); g_uart_n += n; return PERIPH_OK; }
size_t periph_uart_read(uint8_t i, uint8_t *d, size_t max) { (void)i; size_t n = g_uart_n < max ? g_uart_n : max; memcpy(d, g_uart_ring, n); memmove(g_uart_ring, g_uart_ring + n, g_uart_n - n); g_uart_n -= n; return n; }
size_t periph_uart_available(uint8_t i) { (void)i; return g_uart_n; }
void periph_uart_close(uint8_t i) { (void)i; }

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

    /* Örnek çevre birimi script'leri (sahte donanımla) */
    static const char *const examples[][2] = {
        { "pwm_fade.lua", "S" }, { "adc_read.lua", "S" }, { "dac_ramp.lua", "S" },
        { "i2c_scan.lua", "0" }, { "spi_loopback.lua", "1" }, { "uart_echo.lua", "S" },
    };
    for (size_t i = 0; i < sizeof examples / sizeof examples[0]; i++) {
        char path[160];
        lua_run_result_t r;
        snprintf(path, sizeof path, SCRIPT_DIR "/%s", examples[i][0]);
        reset_state(300);
        r = run_file(path, err, sizeof err);
        /* "S": durdurulana kadar çalışmalı; "0"/"1": kendiliğinden bitmeli
           (spi_loopback sahte SPI'da +1 döndürdüğü için -1 ile biter = OK) */
        if (examples[i][1][0] == 'S') {
            CHECK(r == LUA_RUN_STOPPED);
        } else {
            CHECK(r == LUA_RUN_OK);
        }
        if (r == LUA_RUN_ERROR || r == LUA_RUN_SYNTAX) {
            printf("  %s: %s\n", examples[i][0], err);
        }
    }

    /* Çevre birimi bağlamaları */
    reset_state(-1);
    CHECK(run_src(
        "assert(adc_read('PA3') == 2048 and adc_mv('PA3') == 1650)\n"
        "dac_mv('PA4', 1650)\n"
        "assert(pwm_start('PB14', 1000, 25.5) == 12) pwm_duty('PB14', 50)\n"
        "local i2c = i2c_open('PB8', 'PB9', 400)\n"
        "local s = i2c:scan() assert(#s == 2 and s[1] == 0x48 and s[2] == 0x68)\n"
        "assert(i2c:write(0x48, {0x01, 0x60}))\n"
        "local r = i2c:read_reg(0x48, 1, 2) assert(r[1] == 0x22 and r[2] == 0x33)\n"
        "local ok, why = i2c:read(0x50, 1) assert(ok == nil and why:find('NACK'))\n"
        "local spi, hz = spi_open('PA5', 'PA6', 'PB5', 2000000, 3) assert(hz == 2000000)\n"
        "local rx = spi:transfer('\\x01\\x02') assert(rx[1] == 2 and rx[2] == 3)\n"
        "assert(#spi:read(4) == 4)\n"
        "local u = uart_open('PD5', 'PD6', 9600)\n"
        "u:write('merhaba\\r\\nkalan') assert(u:readline(10) == 'merhaba')\n"
        "assert(u:available() == 5 and u:read() == 'kalan')\n"
        "i2c:close() local ok2, e2 = pcall(i2c.write, i2c, 0x48, 1) assert(not ok2 and e2:find('kapalı'))\n"
        "return 0", err, sizeof err, 96 * 1024) == LUA_RUN_OK);
    if (err[0]) printf("  hata: %s\n", err);
    CHECK(g_dac == 2047 && g_pwm_hz == 1000 && g_pwm_duty == 500);
    CHECK(g_i2c_last_n == 2 && g_i2c_last[1] == 0x60);

    /* Hatalı argümanlar açıklayıcı hata verir */
    reset_state(-1);
    CHECK(run_src("adc_read('PB15')", err, sizeof err, 96 * 1024) == LUA_RUN_ERROR);
    CHECK(strstr(err, "adc_read: hata") != NULL);
    CHECK(run_src("pwm_start('PB14', 1000, 150)", err, sizeof err, 96 * 1024) == LUA_RUN_ERROR);
    CHECK(strstr(err, "doluluk") != NULL);
    CHECK(run_src("i2c_open('PB8', 'PB9'):write(0x48, {300})", err, sizeof err, 96 * 1024) == LUA_RUN_ERROR);
    CHECK(strstr(err, "0..255") != NULL);

    /* Pin tablosu (ST verisinden üretilmiş) */
    const pinmap_entry_t *e;
    e = pinmap_find(1, 8, PF_I2C_SCL, 1); CHECK(e && e->af == 4);           /* PB8 I2C1_SCL AF4 */
    e = pinmap_find(1, 8, PF_I2C_SCL, 4); CHECK(e && e->af == 6);           /* PB8 I2C4_SCL AF6 */
    e = pinmap_find(1, 14, PF_PWM, 0);    CHECK(e && e->inst == 12 && e->ch == 1 && e->af == 2);
    e = pinmap_find(0, 5, PF_DAC, 0);     CHECK(e && e->ch == 2);           /* PA5 DAC1_OUT2 */
    e = pinmap_find(3, 5, PF_UART_TX, 0); CHECK(e && e->inst == 2 && e->af == 7);
    e = pinmap_find(0, 3, PF_ADC, 1);     CHECK(e && e->ch == 15);          /* PA3 ADC1_INP15 */
    CHECK(pinmap_find(3, 8, PF_UART_TX, 3) == NULL);                        /* USART3 (konsol) hariç */

    return TEST_RESULT();
}
