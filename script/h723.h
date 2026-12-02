/**
 * @file    h723.h
 * @brief   H723 script API'si: "env" modülündeki host fonksiyonları.
 *
 * Script'ler PC'de wasm32'ye derlenir (bkz. build.sh). Giriş noktası:
 *     __attribute__((export_name("run"))) int32_t run(void);
 * 0 normal bitiş, negatif değer hata anlamına gelir.
 */
#ifndef H723_SCRIPT_H
#define H723_SCRIPT_H

#include <stdint.h>

#define HOST(n) __attribute__((import_module("env"), import_name(n)))

/** Port numaraları */
enum { PORT_A, PORT_B, PORT_C, PORT_D, PORT_E, PORT_F, PORT_G, PORT_H };

/** pin_mode modları */
enum { PIN_INPUT = 0, PIN_OUTPUT = 1, PIN_INPUT_PULLUP = 2, PIN_INPUT_PULLDOWN = 3 };

/** Pini sahiplenir. 0 başarılı; -1 geçersiz, -2 izin listesinde değil, -3 meşgul. */
HOST("pin_claim")   int32_t pin_claim(int32_t port, int32_t pin);
/** Pin modunu ayarlar. 0 başarılı. */
HOST("pin_mode")    int32_t pin_mode(int32_t port, int32_t pin, int32_t mode);
/** Çıkış pinine yazar (0/1). */
HOST("pin_write")   void    pin_write(int32_t port, int32_t pin, int32_t v);
/** Pini okur (0/1). */
HOST("pin_read")    int32_t pin_read(int32_t port, int32_t pin);
/** Pini bırakır; eski yapılandırması geri yüklenir. */
HOST("pin_release") void    pin_release(int32_t port, int32_t pin);
/** Bekler; bu sırada "Durdur" isteği algılanır. */
HOST("delay_ms")    void    delay_ms(int32_t ms);
/** Web konsoluna bir satır yazar. */
HOST("log_str")     void    log_str(const char *s);

#endif /* H723_SCRIPT_H */
