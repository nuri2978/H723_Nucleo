/**
 * @file    button_toggle.c
 * @brief   Örnek: B1 mavi butona her basışta LD3 (kırmızı LED, PB14) durum değiştirir.
 *
 * Buton 10 ms aralıkla okunur; basılma kenarında (bırakılı -> basılı) LED ters
 * çevrilir. 30 ms'lik bekleme ark (debounce) etkisini giderir.
 */
#include "h723.h"

#define LED_PORT  PORT_B
#define LED_PIN   14            /* LD3, kırmızı */
#define BTN_PORT  PORT_C
#define BTN_PIN   13            /* B1, basılıyken 1 */

/**
 * @brief Script giriş noktası.
 * @return 0 normal bitiş, negatif hata (pin alınamazsa -1)
 */
__attribute__((export_name("run")))
int32_t run(void)
{
    int32_t led = 0;
    int32_t prev = 0;

    if (pin_claim(LED_PORT, LED_PIN) != 0 || pin_claim(BTN_PORT, BTN_PIN) != 0) {
        log_str("pin alinamadi");
        return -1;
    }
    pin_mode(LED_PORT, LED_PIN, PIN_OUTPUT);
    pin_mode(BTN_PORT, BTN_PIN, PIN_INPUT);
    pin_write(LED_PORT, LED_PIN, led);
    log_str("B1'e basin: LD3 yanar/soner");

    for (;;) {
        int32_t now = pin_read(BTN_PORT, BTN_PIN);

        if (now && !prev) {             /* basılma kenarı */
            led ^= 1;
            pin_write(LED_PORT, LED_PIN, led);
            log_str(led ? "LD3 ON" : "LD3 OFF");
            delay_ms(30);               /* debounce */
        }
        prev = now;
        delay_ms(10);
    }
}
