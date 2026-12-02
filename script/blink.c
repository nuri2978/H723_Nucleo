/**
 * @file    blink.c
 * @brief   Örnek script: LD3 (PB14) yanıp söner; B1 (PC13) basılıyken hızlanır.
 *
 * Derleme: ./build.sh blink.c   ->  blink.wasm (ve wamrc varsa blink.aot)
 */
#include "h723.h"

/**
 * @brief Script giriş noktası. "Durdur" ile delay_ms içinde sonlandırılır.
 */
__attribute__((export_name("run")))
int32_t run(void)
{
    if (pin_claim(PORT_B, 14) != 0 || pin_claim(PORT_C, 13) != 0) {
        log_str("pin alinamadi");
        return -1;
    }
    pin_mode(PORT_B, 14, PIN_OUTPUT);   /* LD3 */
    pin_mode(PORT_C, 13, PIN_INPUT);    /* B1  */
    log_str("blink basladi");

    for (int32_t s = 0;; s ^= 1) {
        pin_write(PORT_B, 14, s);
        delay_ms(pin_read(PORT_C, 13) ? 100 : 500);
    }
}
