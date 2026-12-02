/**
 * @file    lua_api.h
 * @brief   Lua script ortamı: sınırlı bellekli durum, GPIO/zaman API'si, durdurma kancası.
 *
 * FreeRTOS'tan bağımsızdır; bekleme, durdurma ve zaman bilgisi aşağıdaki
 * kancalarla alınır (kartta script_host.c, PC testinde test kodu sağlar).
 *
 * Script'e açılan global fonksiyonlar (pin: "PB14" ya da port, pin):
 *   pin_claim(pin)         -> true | false, "sebep"
 *   pin_mode(pin, mode)       mode: INPUT, OUTPUT, INPUT_PULLUP, INPUT_PULLDOWN
 *   pin_write(pin, v)         v: 0/1 ya da false/true
 *   pin_toggle(pin)
 *   pin_read(pin)          -> 0 | 1
 *   pin_release(pin)
 *   delay_ms(ms)
 *   millis()               -> açılıştan beri ms
 *   print(...)                web konsoluna yazar
 * Sabitler: PORT_A..PORT_H, INPUT, OUTPUT, INPUT_PULLUP, INPUT_PULLDOWN
 * Çevre birimleri (ADC/DAC/PWM/I2C/SPI/UART): bkz. lua_periph.c
 */
#ifndef LUA_API_H
#define LUA_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lua.h"

#define LUA_API_HOOK_COUNT  1000    /* durdurma kontrolü: her 1000 VM komutunda */

/** @brief Script çalıştırma sonucu. */
typedef enum {
    LUA_RUN_OK = 0,         /* normal bitiş */
    LUA_RUN_SYNTAX,         /* sözdizimi hatası (çalıştırılmadı) */
    LUA_RUN_ERROR,          /* çalışma anı hatası */
    LUA_RUN_STOPPED,        /* kullanıcı durdurdu */
    LUA_RUN_NOMEM           /* bellek sınırı aşıldı */
} lua_run_result_t;

/** @brief Okuyucu: kaynak kodu parça parça verir (NULL/0 = son). */
typedef const char *(*lua_api_reader_fn)(void *ctx, size_t *len);

/**
 * @brief Bellek sınırlı yeni bir Lua durumu oluşturur ve API'yi kaydeder.
 * @param mem_limit Bayt cinsinden bellek sınırı
 * @return NULL: bellek yetersiz
 */
lua_State *lua_api_new(size_t mem_limit);

/**
 * @brief Kaynağı derler (yalnızca metin; bytecode reddedilir).
 * @param name  Hata mesajlarındaki ad ("blink:5: ...")
 * @param[out] err Hata mesajı
 */
lua_run_result_t lua_api_load(lua_State *L, lua_api_reader_fn reader, void *ctx,
                              const char *name, char *err, size_t cap);

/**
 * @brief Derlenmiş script'i çalıştırır.
 * @param[out] ret Script bir tamsayı döndürdüyse değeri (yoksa 0)
 */
lua_run_result_t lua_api_run(lua_State *L, char *err, size_t cap, int64_t *ret);

/** @brief Durumu kapatır ve tüm belleği serbest bırakır. */
void lua_api_close(lua_State *L);

/** @brief Son durumun en yüksek bellek kullanımı (bayt). */
size_t lua_api_mem_peak(void);

/* --- Platform tarafından sağlanan kancalar --------------------------------- */

/** @brief Durdurma isteği var mı? */
bool script_stop_requested(void);

/** @brief ms kadar uyur (delay_ms dilimleri için). */
void script_sleep_ms(uint32_t ms);

/** @brief Açılıştan beri ms. */
uint32_t script_uptime_ms(void);

/** @brief Hash tohumu için rastgele değer. */
unsigned int h723_lua_seed(void);

#endif /* LUA_API_H */
