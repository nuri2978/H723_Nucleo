/**
 * @file    led_toggle.c
 * @brief   Örnek: LD2 (sarı LED, PE1) her 500 ms'de bir yanıp söner.
 *
 * Kullanım: web arayüzü -> Scriptler -> led_toggle.wasm yükle -> Kaydet -> Çalıştır.
 * "Durdur" ile delay_ms içinde sonlandırılır; LED pini eski hâline döner.
 */
#include "h723.h"

#define LED_PORT     PORT_E
#define LED_PIN      1          /* LD2, sarı */
#define PERIOD_MS    500

/**
 * @brief Script giriş noktası.
 * @return 0 normal bitiş, negatif hata (pin alınamazsa -1)
 */
__attribute__((export_name("run")))
int32_t run(void)
{
    if (pin_claim(LED_PORT, LED_PIN) != 0) {
        log_str("LD2 alinamadi");
        return -1;
    }
    pin_mode(LED_PORT, LED_PIN, PIN_OUTPUT);
    log_str("LD2 toggle basladi");

    for (int32_t state = 0;; state ^= 1) {
        pin_write(LED_PORT, LED_PIN, state);
        delay_ms(PERIOD_MS);
    }
}
