/**
 * @file    lua_periph.c
 * @brief   Çevre birimlerinin Lua bağlamaları: ADC, DAC, PWM ve I2C/SPI/UART nesneleri.
 *
 *   adc_read(pin)                 -> 0..4095        adc_mv(pin)      -> mV
 *   dac_write(pin, 0..4095)                         dac_mv(pin, mV)
 *   pwm_start(pin, hz, duty%)     -> timer no       pwm_duty(pin, duty%)   pwm_stop(pin)
 *   i2c_open(scl, sda [, kHz])    -> i2c nesnesi
 *       i2c:write(adr, veri)  i2c:read(adr, n)  i2c:write_reg(adr, reg, veri)
 *       i2c:read_reg(adr, reg, n)  i2c:scan()  i2c:close()
 *   spi_open(sck, miso, mosi [, Hz [, mod]]) -> spi nesnesi  (miso/mosi nil olabilir)
 *       spi:transfer(veri) spi:write(veri) spi:read(n) spi:close()
 *   uart_open(tx, rx [, baud])    -> uart nesnesi  (tx/rx nil olabilir)
 *       uart:write(veri) uart:read([n [, ms]]) uart:readline([ms]) uart:available() uart:close()
 *
 * "veri": metin ("AT\r\n") ya da bayt tablosu ({0x01, 0xFF}). Okumalar I2C/SPI'da
 * bayt tablosu, UART'ta metin döndürür. Hatalarda nil, "sebep" döner.
 */
#include "script/lua_api.h"
#include "script/lua_periph.h"

#include <stdlib.h>
#include <string.h>

#include "lauxlib.h"

#include "script/periph.h"

#define MT_I2C   "h723.i2c"
#define MT_SPI   "h723.spi"
#define MT_UART  "h723.uart"

/** @brief Veri yolu nesnesi (userdata). */
typedef struct {
    uint8_t inst;
    bool    open;
} bus_t;

/* ======================================================================== */
/*  Yardımcılar                                                               */
/* ======================================================================== */

/** @brief Durdurma isteğinde script'i sonlandırır. */
static void check_stop(lua_State *L)
{
    if (script_stop_requested()) {
        luaL_error(L, "stopped");
    }
}

/**
 * @brief Pin argümanı: "PB14" ya da nil (isteğe bağlı pinlerde).
 *        (port, pin) sayı biçimi de kabul edilir ama yalnızca tek pinli fonksiyonlarda.
 */
static pin_ref_t opt_pin(lua_State *L, int idx, bool optional)
{
    pin_ref_t r = { PERIPH_PIN_NONE, 0 };

    if (optional && lua_isnoneornil(L, idx)) {
        return r;
    }
    const char *s = luaL_checkstring(L, idx);
    if (s[0] == 'P' || s[0] == 'p') {
        s++;
    }
    const char c = (char)(s[0] & ~0x20);
    char *end = NULL;
    const long n = (c >= 'A' && c <= 'H' && s[1] != '\0') ? strtol(s + 1, &end, 10) : -1;
    if (n < 0 || n > 15 || end == NULL || *end != '\0') {
        luaL_argerror(L, idx, "geçersiz pin adı (ör. \"PB8\")");
    }
    r.port = (uint8_t)(c - 'A');
    r.pin  = (uint8_t)n;
    return r;
}

/** @brief Zorunlu pin argümanı. */
static pin_ref_t check_pin(lua_State *L, int idx)
{
    return opt_pin(L, idx, false);
}

/**
 * @brief Veri argümanını bayt dizisine çevirir: metin ya da 0..255 tablosu.
 * @return Bayt sayısı
 */
static size_t get_bytes(lua_State *L, int idx, uint8_t *buf, size_t cap)
{
    size_t n = 0;

    if (lua_type(L, idx) == LUA_TSTRING) {
        const char *s = lua_tolstring(L, idx, &n);
        luaL_argcheck(L, n <= cap, idx, "en fazla 256 bayt");
        memcpy(buf, s, n);
        return n;
    }
    if (lua_type(L, idx) == LUA_TNUMBER) {
        const lua_Integer v = luaL_checkinteger(L, idx);
        luaL_argcheck(L, v >= 0 && v <= 255, idx, "bayt 0..255 olmalı");
        buf[0] = (uint8_t)v;
        return 1;
    }
    luaL_checktype(L, idx, LUA_TTABLE);
    n = (size_t)luaL_len(L, idx);
    luaL_argcheck(L, n <= cap, idx, "en fazla 256 bayt");
    for (size_t i = 0; i < n; i++) {
        lua_geti(L, idx, (lua_Integer)i + 1);
        const lua_Integer v = luaL_checkinteger(L, -1);
        luaL_argcheck(L, v >= 0 && v <= 255, idx, "bayt 0..255 olmalı");
        buf[i] = (uint8_t)v;
        lua_pop(L, 1);
    }
    return n;
}

/** @brief Bayt dizisini Lua tablosu olarak yığına koyar. */
static void push_bytes(lua_State *L, const uint8_t *d, size_t n)
{
    lua_createtable(L, (int)n, 0);
    for (size_t i = 0; i < n; i++) {
        lua_pushinteger(L, d[i]);
        lua_rawseti(L, -2, (lua_Integer)i + 1);
    }
}

/** @brief Okuma uzunluğu argümanı (1..256). */
static size_t check_len(lua_State *L, int idx)
{
    const lua_Integer n = luaL_checkinteger(L, idx);

    luaL_argcheck(L, n >= 1 && n <= (lua_Integer)PERIPH_XFER_MAX, idx, "1..256 bayt");
    return (size_t)n;
}

/** @brief Başarı: true; hata: nil, "sebep". */
static int push_result(lua_State *L, periph_err_t e)
{
    if (e == PERIPH_OK) {
        lua_pushboolean(L, 1);
        return 1;
    }
    lua_pushnil(L);
    lua_pushstring(L, periph_err_str(e));
    return 2;
}

/** @brief Pin/açma hatalarını açıklayıcı Lua hatasına çevirir. */
static int raise(lua_State *L, const char *what, periph_err_t e)
{
    return luaL_error(L, "%s: %s", what, periph_err_str(e));
}

/** @brief Açık veri yolu nesnesini alır; kapalıysa hata verir. */
static bus_t *check_bus(lua_State *L, const char *mt)
{
    bus_t *b = luaL_checkudata(L, 1, mt);

    if (!b->open) {
        luaL_error(L, "veri yolu kapalı");
    }
    check_stop(L);
    return b;
}

/** @brief Yeni veri yolu nesnesi oluşturur. */
static void push_bus(lua_State *L, const char *mt, uint8_t inst)
{
    bus_t *b = lua_newuserdatauv(L, sizeof *b, 0);

    b->inst = inst;
    b->open = true;
    luaL_setmetatable(L, mt);
}

/* ======================================================================== */
/*  ADC / DAC                                                                 */
/* ======================================================================== */

/** @brief adc_read(pin) -> 0..4095 */
static int l_adc_read(lua_State *L)
{
    uint16_t raw;
    periph_err_t e;

    check_stop(L);
    e = periph_adc_read(check_pin(L, 1), &raw);
    if (e != PERIPH_OK) {
        return raise(L, "adc_read", e);
    }
    lua_pushinteger(L, raw);
    return 1;
}

/** @brief adc_mv(pin) -> mV (ölçülen VDDA ile ölçeklenir) */
static int l_adc_mv(lua_State *L)
{
    uint16_t raw;
    periph_err_t e;

    check_stop(L);
    e = periph_adc_read(check_pin(L, 1), &raw);
    if (e != PERIPH_OK) {
        return raise(L, "adc_mv", e);
    }
    lua_pushinteger(L, (lua_Integer)(((uint32_t)raw * periph_vdda_mv() + 2047U) / 4095U));
    return 1;
}

/** @brief dac_write(pin, 0..4095) */
static int l_dac_write(lua_State *L)
{
    const pin_ref_t p = check_pin(L, 1);
    const lua_Integer v = luaL_checkinteger(L, 2);
    periph_err_t e;

    check_stop(L);
    luaL_argcheck(L, v >= 0 && v <= 4095, 2, "0..4095");
    e = periph_dac_write(p, (uint16_t)v);
    return (e == PERIPH_OK) ? 0 : raise(L, "dac_write", e);
}

/** @brief dac_mv(pin, mV) */
static int l_dac_mv(lua_State *L)
{
    const pin_ref_t p = check_pin(L, 1);
    const lua_Integer mv = luaL_checkinteger(L, 2);
    const uint32_t vdda = periph_vdda_mv();
    periph_err_t e;

    check_stop(L);
    luaL_argcheck(L, mv >= 0 && mv <= (lua_Integer)vdda, 2, "0..VDDA mV");
    e = periph_dac_write(p, (uint16_t)(((uint32_t)mv * 4095U) / vdda));
    return (e == PERIPH_OK) ? 0 : raise(L, "dac_mv", e);
}

/* ======================================================================== */
/*  PWM                                                                       */
/* ======================================================================== */

/** @brief Doluluk argümanı (0..100 %, ondalıklı) -> 0.1 % birimi. */
static uint32_t check_duty(lua_State *L, int idx)
{
    const lua_Number d = luaL_checknumber(L, idx);

    luaL_argcheck(L, d >= 0 && d <= 100, idx, "doluluk 0..100 %");
    return (uint32_t)(d * 10.0 + 0.5);
}

/** @brief pwm_start(pin, hz, duty%) -> timer no */
static int l_pwm_start(lua_State *L)
{
    const pin_ref_t p = check_pin(L, 1);
    const lua_Integer hz = luaL_checkinteger(L, 2);
    const uint32_t duty = check_duty(L, 3);
    uint8_t tim = 0;
    periph_err_t e;

    check_stop(L);
    luaL_argcheck(L, hz >= 1 && hz <= 10000000, 2, "1 Hz .. 10 MHz");
    e = periph_pwm_start(p, (uint32_t)hz, duty, &tim);
    if (e != PERIPH_OK) {
        return raise(L, "pwm_start", e);
    }
    lua_pushinteger(L, tim);
    return 1;
}

/** @brief pwm_duty(pin, duty%) */
static int l_pwm_duty(lua_State *L)
{
    const pin_ref_t p = check_pin(L, 1);
    periph_err_t e;

    check_stop(L);
    e = periph_pwm_duty(p, check_duty(L, 2));
    return (e == PERIPH_OK) ? 0 : raise(L, "pwm_duty", e);
}

/** @brief pwm_stop(pin) */
static int l_pwm_stop(lua_State *L)
{
    check_stop(L);
    (void)periph_pwm_stop(check_pin(L, 1));
    return 0;
}

/* ======================================================================== */
/*  I2C                                                                       */
/* ======================================================================== */

/** @brief I2C adres argümanı (7 bit). */
static uint8_t check_addr(lua_State *L, int idx)
{
    const lua_Integer a = luaL_checkinteger(L, idx);

    luaL_argcheck(L, a >= 0 && a <= 0x7F, idx, "7 bit adres 0x00..0x7F");
    return (uint8_t)a;
}

/** @brief i2c_open(scl, sda [, kHz]) -> nesne */
static int l_i2c_open(lua_State *L)
{
    const pin_ref_t scl = check_pin(L, 1), sda = check_pin(L, 2);
    const lua_Integer khz = luaL_optinteger(L, 3, 100);
    uint8_t inst;
    uint32_t actual;
    periph_err_t e;

    check_stop(L);
    luaL_argcheck(L, khz >= 10 && khz <= 400, 3, "10..400 kHz");
    e = periph_i2c_open(scl, sda, (uint32_t)khz, &inst, &actual);
    if (e != PERIPH_OK) {
        return raise(L, "i2c_open", e);
    }
    push_bus(L, MT_I2C, inst);
    return 1;
}

/** @brief i2c:write(adr, veri) -> true | nil, "sebep" */
static int l_i2c_write(lua_State *L)
{
    bus_t *b = check_bus(L, MT_I2C);
    uint8_t buf[PERIPH_XFER_MAX];
    const uint8_t addr = check_addr(L, 2);
    const size_t n = get_bytes(L, 3, buf, sizeof buf);

    return push_result(L, periph_i2c_write(b->inst, addr, buf, n));
}

/** @brief i2c:read(adr, n) -> {bayt...} | nil, "sebep" */
static int l_i2c_read(lua_State *L)
{
    bus_t *b = check_bus(L, MT_I2C);
    uint8_t buf[PERIPH_XFER_MAX];
    const uint8_t addr = check_addr(L, 2);
    const size_t n = check_len(L, 3);
    const periph_err_t e = periph_i2c_read(b->inst, addr, buf, n);

    if (e != PERIPH_OK) {
        return push_result(L, e);
    }
    push_bytes(L, buf, n);
    return 1;
}

/** @brief i2c:write_reg(adr, reg, veri) */
static int l_i2c_write_reg(lua_State *L)
{
    bus_t *b = check_bus(L, MT_I2C);
    uint8_t buf[PERIPH_XFER_MAX];
    const uint8_t addr = check_addr(L, 2);
    const lua_Integer reg = luaL_checkinteger(L, 3);
    size_t n;

    luaL_argcheck(L, reg >= 0 && reg <= 255, 3, "register 0..255");
    n = get_bytes(L, 4, buf, sizeof buf);
    return push_result(L, periph_i2c_write_reg(b->inst, addr, (uint8_t)reg, buf, n));
}

/** @brief i2c:read_reg(adr, reg, n) -> {bayt...} */
static int l_i2c_read_reg(lua_State *L)
{
    bus_t *b = check_bus(L, MT_I2C);
    uint8_t buf[PERIPH_XFER_MAX];
    const uint8_t addr = check_addr(L, 2);
    const lua_Integer reg = luaL_checkinteger(L, 3);
    size_t n;
    periph_err_t e;

    luaL_argcheck(L, reg >= 0 && reg <= 255, 3, "register 0..255");
    n = check_len(L, 4);
    e = periph_i2c_read_reg(b->inst, addr, (uint8_t)reg, buf, n);
    if (e != PERIPH_OK) {
        return push_result(L, e);
    }
    push_bytes(L, buf, n);
    return 1;
}

/** @brief i2c:scan() -> {adres...} (0x08..0x77 taranır) */
static int l_i2c_scan(lua_State *L)
{
    bus_t *b = check_bus(L, MT_I2C);
    lua_Integer k = 0;

    lua_newtable(L);
    for (uint8_t a = 0x08; a <= 0x77; a++) {
        check_stop(L);
        if (periph_i2c_probe(b->inst, a)) {
            lua_pushinteger(L, a);
            lua_rawseti(L, -2, ++k);
        }
    }
    return 1;
}

/** @brief i2c:close() (ve çöp toplayıcı) */
static int l_i2c_close(lua_State *L)
{
    bus_t *b = luaL_checkudata(L, 1, MT_I2C);

    if (b->open) {
        periph_i2c_close(b->inst);
        b->open = false;
    }
    return 0;
}

/* ======================================================================== */
/*  SPI                                                                       */
/* ======================================================================== */

/** @brief spi_open(sck, miso, mosi [, Hz [, mod]]) -> nesne */
static int l_spi_open(lua_State *L)
{
    const pin_ref_t sck = check_pin(L, 1), miso = opt_pin(L, 2, true), mosi = opt_pin(L, 3, true);
    const lua_Integer hz = luaL_optinteger(L, 4, 1000000);
    const lua_Integer mode = luaL_optinteger(L, 5, 0);
    uint8_t inst;
    uint32_t actual;
    periph_err_t e;

    check_stop(L);
    luaL_argcheck(L, hz >= 1000 && hz <= 50000000, 4, "1 kHz .. 50 MHz");
    luaL_argcheck(L, mode >= 0 && mode <= 3, 5, "mod 0..3");
    e = periph_spi_open(sck, miso, mosi, (uint32_t)hz, (uint8_t)mode, &inst, &actual);
    if (e != PERIPH_OK) {
        return raise(L, "spi_open", e);
    }
    push_bus(L, MT_SPI, inst);
    lua_pushinteger(L, (lua_Integer)actual);
    return 2;
}

/** @brief spi:transfer(veri) -> {alınan bayt...} */
static int l_spi_transfer(lua_State *L)
{
    bus_t *b = check_bus(L, MT_SPI);
    uint8_t tx[PERIPH_XFER_MAX], rx[PERIPH_XFER_MAX];
    const size_t n = get_bytes(L, 2, tx, sizeof tx);
    periph_err_t e;

    luaL_argcheck(L, n > 0U, 2, "boş veri");
    e = periph_spi_transfer(b->inst, tx, rx, n);
    if (e != PERIPH_OK) {
        return push_result(L, e);
    }
    push_bytes(L, rx, n);
    return 1;
}

/** @brief spi:write(veri) */
static int l_spi_write(lua_State *L)
{
    bus_t *b = check_bus(L, MT_SPI);
    uint8_t tx[PERIPH_XFER_MAX];
    const size_t n = get_bytes(L, 2, tx, sizeof tx);

    luaL_argcheck(L, n > 0U, 2, "boş veri");
    return push_result(L, periph_spi_transfer(b->inst, tx, NULL, n));
}

/** @brief spi:read(n) -> {bayt...} (0xFF gönderilerek) */
static int l_spi_read(lua_State *L)
{
    bus_t *b = check_bus(L, MT_SPI);
    uint8_t rx[PERIPH_XFER_MAX];
    const size_t n = check_len(L, 2);
    const periph_err_t e = periph_spi_transfer(b->inst, NULL, rx, n);

    if (e != PERIPH_OK) {
        return push_result(L, e);
    }
    push_bytes(L, rx, n);
    return 1;
}

/** @brief spi:close() */
static int l_spi_close(lua_State *L)
{
    bus_t *b = luaL_checkudata(L, 1, MT_SPI);

    if (b->open) {
        periph_spi_close(b->inst);
        b->open = false;
    }
    return 0;
}

/* ======================================================================== */
/*  UART                                                                      */
/* ======================================================================== */

/** @brief uart_open(tx, rx [, baud]) -> nesne */
static int l_uart_open(lua_State *L)
{
    const pin_ref_t tx = opt_pin(L, 1, true), rx = opt_pin(L, 2, true);
    const lua_Integer baud = luaL_optinteger(L, 3, 115200);
    uint8_t inst;
    periph_err_t e;

    check_stop(L);
    luaL_argcheck(L, baud >= 300 && baud <= 10000000, 3, "300 .. 10000000 baud");
    e = periph_uart_open(tx, rx, (uint32_t)baud, &inst);
    if (e != PERIPH_OK) {
        return raise(L, "uart_open", e);
    }
    push_bus(L, MT_UART, inst);
    return 1;
}

/** @brief uart:write(veri) */
static int l_uart_write(lua_State *L)
{
    bus_t *b = check_bus(L, MT_UART);
    uint8_t buf[PERIPH_XFER_MAX];
    const size_t n = get_bytes(L, 2, buf, sizeof buf);

    return push_result(L, periph_uart_write(b->inst, buf, n));
}

/**
 * @brief uart:read([n [, ms]]) -> metin. n bayt gelene kadar en fazla ms bekler
 *        (varsayılan: n = bekleyen her şey, ms = 0). Hiç veri yoksa "" döner.
 */
static int l_uart_read(lua_State *L)
{
    bus_t *b = check_bus(L, MT_UART);
    const lua_Integer want = luaL_optinteger(L, 2, PERIPH_XFER_MAX);
    lua_Integer ms = luaL_optinteger(L, 3, 0);
    uint8_t buf[PERIPH_XFER_MAX];
    size_t n = 0;

    luaL_argcheck(L, want >= 1 && want <= (lua_Integer)PERIPH_XFER_MAX, 2, "1..256 bayt");
    for (;;) {
        n += periph_uart_read(b->inst, buf + n, (size_t)want - n);
        if (n >= (size_t)want || ms <= 0) {
            break;
        }
        script_sleep_ms(1);
        ms--;
        check_stop(L);
    }
    lua_pushlstring(L, (const char *)buf, n);
    return 1;
}

/**
 * @brief uart:readline([ms]) -> satır ("\r\n" atılır) ya da süre dolarsa nil.
 */
static int l_uart_readline(lua_State *L)
{
    bus_t *b = check_bus(L, MT_UART);
    lua_Integer ms = luaL_optinteger(L, 2, 1000);
    uint8_t buf[PERIPH_XFER_MAX];
    size_t n = 0;

    for (;;) {
        uint8_t c;
        if (periph_uart_read(b->inst, &c, 1) == 1U) {
            if (c == '\n') {
                if (n > 0U && buf[n - 1U] == '\r') {
                    n--;
                }
                lua_pushlstring(L, (const char *)buf, n);
                return 1;
            }
            if (n < sizeof buf) {
                buf[n++] = c;
            }
            continue;
        }
        if (ms-- <= 0) {
            lua_pushnil(L);
            return 1;
        }
        script_sleep_ms(1);
        check_stop(L);
    }
}

/** @brief uart:available() -> bekleyen bayt sayısı */
static int l_uart_available(lua_State *L)
{
    bus_t *b = check_bus(L, MT_UART);

    lua_pushinteger(L, (lua_Integer)periph_uart_available(b->inst));
    return 1;
}

/** @brief uart:close() */
static int l_uart_close(lua_State *L)
{
    bus_t *b = luaL_checkudata(L, 1, MT_UART);

    if (b->open) {
        periph_uart_close(b->inst);
        b->open = false;
    }
    return 0;
}

/* ======================================================================== */
/*  Kayıt                                                                     */
/* ======================================================================== */

/** @brief Metotlarıyla bir sınıf (metatablo) tanımlar. */
static void new_class(lua_State *L, const char *mt, const luaL_Reg *methods, lua_CFunction close)
{
    luaL_newmetatable(L, mt);
    lua_newtable(L);
    luaL_setfuncs(L, methods, 0);
    lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, close);
    lua_setfield(L, -2, "__gc");
    lua_pushcfunction(L, close);
    lua_setfield(L, -2, "__close");
    lua_pop(L, 1);
}

/** @brief Çevre birimi fonksiyonlarını ve sınıflarını kaydeder. */
void lua_periph_register(lua_State *L)
{
    static const luaL_Reg globals[] = {
        { "adc_read",  l_adc_read },  { "adc_mv",    l_adc_mv },
        { "dac_write", l_dac_write }, { "dac_mv",    l_dac_mv },
        { "pwm_start", l_pwm_start }, { "pwm_duty",  l_pwm_duty }, { "pwm_stop", l_pwm_stop },
        { "i2c_open",  l_i2c_open },  { "spi_open",  l_spi_open }, { "uart_open", l_uart_open },
        { NULL, NULL }
    };
    static const luaL_Reg i2c_m[] = {
        { "write", l_i2c_write }, { "read", l_i2c_read }, { "write_reg", l_i2c_write_reg },
        { "read_reg", l_i2c_read_reg }, { "scan", l_i2c_scan }, { "close", l_i2c_close }, { NULL, NULL }
    };
    static const luaL_Reg spi_m[] = {
        { "transfer", l_spi_transfer }, { "write", l_spi_write }, { "read", l_spi_read },
        { "close", l_spi_close }, { NULL, NULL }
    };
    static const luaL_Reg uart_m[] = {
        { "write", l_uart_write }, { "read", l_uart_read }, { "readline", l_uart_readline },
        { "available", l_uart_available }, { "close", l_uart_close }, { NULL, NULL }
    };

    new_class(L, MT_I2C, i2c_m, l_i2c_close);
    new_class(L, MT_SPI, spi_m, l_spi_close);
    new_class(L, MT_UART, uart_m, l_uart_close);
    lua_pushglobaltable(L);
    luaL_setfuncs(L, globals, 0);
    lua_pop(L, 1);
}
