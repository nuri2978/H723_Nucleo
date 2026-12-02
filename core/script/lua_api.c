/**
 * @file    lua_api.c
 * @brief   Lua script ortamı: bellek sınırlı ayırıcı, GPIO/zaman fonksiyonları,
 *          durdurma kancası ve güvenli kütüphane seçimi.
 */
#include "script/lua_api.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lauxlib.h"
#include "lualib.h"

#include "gpio/pin_manager.h"
#include "script/lua_periph.h"
#include "script/script_log.h"

#define DELAY_SLICE_MS 10U

/** @brief Ayırıcı muhasebesi (aynı anda tek script çalışır). */
typedef struct {
    size_t used;
    size_t limit;
    size_t peak;
    bool   nomem;
} mem_ctx_t;

static mem_ctx_t s_mem;

/* ======================================================================== */
/*  Bellek                                                                    */
/* ======================================================================== */

/**
 * @brief Lua ayırıcısı: sınırı aşan istekleri reddeder (script "not enough
 *        memory" hatasıyla durur, sistem etkilenmez). Küçültme asla başarısız olmaz.
 */
static void *l_alloc(void *ud, void *ptr, size_t osize, size_t nsize)
{
    mem_ctx_t *m = ud;
    void *p;

    if (ptr == NULL) {
        osize = 0;                      /* ptr NULL iken osize tür bilgisidir */
    }
    if (nsize == 0U) {
        free(ptr);
        m->used -= osize;
        return NULL;
    }
    if (nsize > osize && m->used - osize + nsize > m->limit) {
        m->nomem = true;
        return NULL;
    }
    p = realloc(ptr, nsize);
    if (p == NULL) {
        if (nsize <= osize) {
            return ptr;                 /* küçültme başarısızsa eski blok kalır */
        }
        m->nomem = true;
        return NULL;
    }
    m->used = m->used - osize + nsize;
    if (m->used > m->peak) {
        m->peak = m->used;
    }
    return p;
}

/** @brief Son durumun en yüksek bellek kullanımı. */
size_t lua_api_mem_peak(void)
{
    return s_mem.peak;
}

/* ======================================================================== */
/*  Yardımcılar                                                               */
/* ======================================================================== */

/** @brief Durdurma isteği varsa "stopped" hatasıyla script'i sonlandırır. */
static void check_stop(lua_State *L)
{
    if (script_stop_requested()) {
        luaL_error(L, "stopped");
    }
}

/** @brief VM sayaç kancası: sonsuz döngüler de durdurulabilir. */
static void stop_hook(lua_State *L, lua_Debug *ar)
{
    (void)ar;
    check_stop(L);
}

/**
 * @brief Pin argümanını okur: "PB14" metni ya da (port, pin) sayı çifti.
 * @return Tüketilen argüman sayısı (1 ya da 2)
 */
static int get_pin(lua_State *L, int idx, uint32_t *port, uint32_t *pin)
{
    if (lua_type(L, idx) == LUA_TSTRING) {
        const char *s = lua_tostring(L, idx);
        char *end;
        long n;

        if (s[0] == 'P' || s[0] == 'p') {
            s++;
        }
        const char c = (char)(s[0] & ~0x20);        /* büyük harfe çevir */
        n = (c >= 'A' && c <= 'H') ? strtol(s + 1, &end, 10) : -1;
        if (n < 0 || n > 15 || s[1] == '\0' || *end != '\0') {
            luaL_argerror(L, idx, "geçersiz pin adı (ör. \"PB14\")");
        }
        *port = (uint32_t)(c - 'A');
        *pin  = (uint32_t)n;
        return 1;
    }
    const lua_Integer po = luaL_checkinteger(L, idx);
    const lua_Integer pi = luaL_checkinteger(L, idx + 1);
    luaL_argcheck(L, po >= 0 && po < (lua_Integer)PM_PORT_COUNT, idx, "port 0..7 (PORT_A..PORT_H)");
    luaL_argcheck(L, pi >= 0 && pi < (lua_Integer)PM_PIN_COUNT, idx + 1, "pin 0..15");
    *port = (uint32_t)po;
    *pin  = (uint32_t)pi;
    return 2;
}

/** @brief Pin script'e ait değilse "pin not claimed" hatası verir. */
static void require_claimed(lua_State *L, uint32_t port, uint32_t pin)
{
    char name[5];

    if (pm_owner(port, pin) != OWNER_SCRIPT) {
        pm_pin_name(port, pin, name);
        luaL_error(L, "pin not claimed: %s (önce pin_claim)", name);
    }
}

/* ======================================================================== */
/*  Script'e açılan fonksiyonlar                                              */
/* ======================================================================== */

/** @brief pin_claim(pin) -> true | false, "sebep" */
static int l_pin_claim(lua_State *L)
{
    uint32_t port, pin;
    const char *why;

    check_stop(L);
    get_pin(L, 1, &port, &pin);
    switch (pm_claim(port, pin, OWNER_SCRIPT)) {
    case PM_OK:
        lua_pushboolean(L, 1);
        return 1;
    case PM_ERR_DENIED: why = "pin kilitli (config/script_pins.h)"; break;
    case PM_ERR_BUSY:   why = "başka bir sahipte (ör. heartbeat)"; break;
    default:            why = "geçersiz pin"; break;
    }
    lua_pushboolean(L, 0);
    lua_pushstring(L, why);
    return 2;
}

/** @brief pin_mode(pin, mode) */
static int l_pin_mode(lua_State *L)
{
    uint32_t port, pin;
    int n;
    lua_Integer mode;

    check_stop(L);
    n = get_pin(L, 1, &port, &pin);
    mode = luaL_checkinteger(L, 1 + n);
    luaL_argcheck(L, mode >= PM_MODE_INPUT && mode <= PM_MODE_INPUT_PD, 1 + n,
                  "INPUT, OUTPUT, INPUT_PULLUP ya da INPUT_PULLDOWN");
    require_claimed(L, port, pin);
    (void)pm_mode(port, pin, OWNER_SCRIPT, (pm_mode_t)mode);
    return 0;
}

/** @brief pin_write(pin, v): v 0/1 ya da false/true */
static int l_pin_write(lua_State *L)
{
    uint32_t port, pin;
    int n, v;

    check_stop(L);
    n = get_pin(L, 1, &port, &pin);
    v = lua_isboolean(L, 1 + n) ? lua_toboolean(L, 1 + n) : (luaL_checkinteger(L, 1 + n) != 0);
    require_claimed(L, port, pin);
    (void)pm_write(port, pin, OWNER_SCRIPT, v != 0);
    return 0;
}

/** @brief pin_toggle(pin) */
static int l_pin_toggle(lua_State *L)
{
    uint32_t port, pin;

    check_stop(L);
    get_pin(L, 1, &port, &pin);
    require_claimed(L, port, pin);
    (void)pm_toggle(port, pin, OWNER_SCRIPT);
    return 0;
}

/** @brief pin_read(pin) -> 0 | 1 */
static int l_pin_read(lua_State *L)
{
    uint32_t port, pin;

    check_stop(L);
    get_pin(L, 1, &port, &pin);
    require_claimed(L, port, pin);
    lua_pushinteger(L, pm_read(port, pin, OWNER_SCRIPT));
    return 1;
}

/** @brief pin_release(pin) */
static int l_pin_release(lua_State *L)
{
    uint32_t port, pin;

    check_stop(L);
    get_pin(L, 1, &port, &pin);
    require_claimed(L, port, pin);
    (void)pm_release(port, pin, OWNER_SCRIPT);
    return 0;
}

/** @brief delay_ms(ms): 10 ms dilimlerle bekler, her dilimde durdurmayı kontrol eder. */
static int l_delay_ms(lua_State *L)
{
    lua_Integer ms = luaL_checkinteger(L, 1);

    check_stop(L);
    while (ms > 0) {
        const uint32_t d = (ms < (lua_Integer)DELAY_SLICE_MS) ? (uint32_t)ms : DELAY_SLICE_MS;
        script_sleep_ms(d);
        ms -= d;
        check_stop(L);
    }
    return 0;
}

/** @brief millis() -> açılıştan beri ms */
static int l_millis(lua_State *L)
{
    lua_pushinteger(L, (lua_Integer)script_uptime_ms());
    return 1;
}

/** @brief print(...): argümanları sekmeyle birleştirip web konsoluna yazar. */
static int l_print(lua_State *L)
{
    const int n = lua_gettop(L);
    luaL_Buffer b;

    check_stop(L);
    luaL_buffinit(L, &b);
    for (int i = 1; i <= n; i++) {
        if (i > 1) {
            luaL_addchar(&b, '\t');
        }
        luaL_tolstring(L, i, NULL);
        luaL_addvalue(&b);
    }
    luaL_pushresult(&b);
    script_log_add(LOG_NORMAL, lua_tostring(L, -1));
    return 0;
}

static const luaL_Reg k_api[] = {
    { "pin_claim",   l_pin_claim },
    { "pin_mode",    l_pin_mode },
    { "pin_write",   l_pin_write },
    { "pin_toggle",  l_pin_toggle },
    { "pin_read",    l_pin_read },
    { "pin_release", l_pin_release },
    { "delay_ms",    l_delay_ms },
    { "millis",      l_millis },
    { "print",       l_print },
    { NULL, NULL }
};

/* ======================================================================== */
/*  Durum yönetimi                                                            */
/* ======================================================================== */

/**
 * @brief Güvenli kütüphaneleri açar (io/os/debug/package yok), dosya ve
 *        bytecode yükleyen fonksiyonları kaldırır.
 */
static void open_libs(lua_State *L)
{
    static const luaL_Reg libs[] = {
        { LUA_GNAME,       luaopen_base },
        { LUA_COLIBNAME,   luaopen_coroutine },
        { LUA_TABLIBNAME,  luaopen_table },
        { LUA_STRLIBNAME,  luaopen_string },
        { LUA_MATHLIBNAME, luaopen_math },
        { LUA_UTF8LIBNAME, luaopen_utf8 },
        { NULL, NULL }
    };
    static const char *const removed[] = { "dofile", "loadfile", "load" };

    for (const luaL_Reg *l = libs; l->func != NULL; l++) {
        luaL_requiref(L, l->name, l->func, 1);
        lua_pop(L, 1);
    }
    for (size_t i = 0; i < sizeof removed / sizeof removed[0]; i++) {
        lua_pushnil(L);
        lua_setglobal(L, removed[i]);
    }
}

/** @brief Sabitleri global olarak tanımlar. */
static void set_constants(lua_State *L)
{
    static const char *const ports[] = {
        "PORT_A", "PORT_B", "PORT_C", "PORT_D", "PORT_E", "PORT_F", "PORT_G", "PORT_H"
    };
    static const struct { const char *name; int v; } modes[] = {
        { "INPUT", PM_MODE_INPUT }, { "OUTPUT", PM_MODE_OUTPUT_PP },
        { "INPUT_PULLUP", PM_MODE_INPUT_PU }, { "INPUT_PULLDOWN", PM_MODE_INPUT_PD },
    };

    for (int i = 0; i < 8; i++) {
        lua_pushinteger(L, i);
        lua_setglobal(L, ports[i]);
    }
    for (size_t i = 0; i < sizeof modes / sizeof modes[0]; i++) {
        lua_pushinteger(L, modes[i].v);
        lua_setglobal(L, modes[i].name);
    }
}

/** @brief Yeni durum: ayırıcı, kütüphaneler, API, sabitler, durdurma kancası. */
lua_State *lua_api_new(size_t mem_limit)
{
    lua_State *L;

    memset(&s_mem, 0, sizeof s_mem);
    s_mem.limit = mem_limit;
    L = lua_newstate(l_alloc, &s_mem);
    if (L == NULL) {
        return NULL;
    }
    open_libs(L);
    lua_pushglobaltable(L);
    luaL_setfuncs(L, k_api, 0);
    lua_pop(L, 1);
    lua_periph_register(L);
    set_constants(L);
    lua_sethook(L, stop_hook, LUA_MASKCOUNT, LUA_API_HOOK_COUNT);
    return L;
}

/** @brief lua_load için okuyucu köprüsü. */
typedef struct {
    lua_api_reader_fn fn;
    void             *ctx;
} reader_ctx_t;

/** @brief lua_Reader imzasına uyarlama. */
static const char *reader_adapter(lua_State *L, void *ud, size_t *size)
{
    reader_ctx_t *r = ud;

    (void)L;
    return r->fn(r->ctx, size);
}

/** @brief Hata mesajını yığından alıp err'e kopyalar. */
static void take_error(lua_State *L, char *err, size_t cap)
{
    const char *msg = lua_tostring(L, -1);

    snprintf(err, cap, "%s", msg != NULL ? msg : "(bilinmeyen hata)");
    lua_pop(L, 1);
}

/** @brief Kaynağı derler. */
lua_run_result_t lua_api_load(lua_State *L, lua_api_reader_fn reader, void *ctx,
                              const char *name, char *err, size_t cap)
{
    reader_ctx_t r = { reader, ctx };
    char chunk[40];
    int st;

    snprintf(chunk, sizeof chunk, "=%s", name);
    st = lua_load(L, reader_adapter, &r, chunk, "t");
    if (st == LUA_OK) {
        return LUA_RUN_OK;
    }
    take_error(L, err, cap);
    return (st == LUA_ERRMEM) ? LUA_RUN_NOMEM : LUA_RUN_SYNTAX;
}

/** @brief Derlenmiş script'i korumalı çağrıyla çalıştırır. */
lua_run_result_t lua_api_run(lua_State *L, char *err, size_t cap, int64_t *ret)
{
    int st = lua_pcall(L, 0, 1, 0);

    *ret = 0;
    if (st == LUA_OK) {
        if (lua_isinteger(L, -1)) {
            *ret = (int64_t)lua_tointeger(L, -1);
        }
        lua_pop(L, 1);
        return LUA_RUN_OK;
    }
    take_error(L, err, cap);
    if (script_stop_requested()) {
        return LUA_RUN_STOPPED;
    }
    return (st == LUA_ERRMEM || s_mem.nomem) ? LUA_RUN_NOMEM : LUA_RUN_ERROR;
}

/** @brief Durumu kapatır. */
void lua_api_close(lua_State *L)
{
    if (L != NULL) {
        lua_close(L);
    }
}
