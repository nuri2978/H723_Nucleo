/**
 * @file    factory_reset.c
 * @brief   Fabrika ayarlarına dönüş: açılışta kullanıcı butonu 5 sn basılı tutulursa.
 */
#include "sys/factory_reset.h"

#include "port.h"
#include "auth/user_db.h"
#include "sys/log.h"
#include "sys/storage.h"

#define FACTORY_HOLD_MS   5000U
#define FACTORY_BLINK_MS  100U

/** @brief Zamanlayıcı başlamadan önce kullanılan meşgul bekleme. */
static void busy_delay_ms(uint32_t ms)
{
    const uint32_t start = port_cycles();
    const uint32_t cycles = (port_cpu_hz() / 1000U) * ms;

    while (port_cycles() - start < cycles) { }
}

/** @brief Butonu 5 sn izler; bu sürede durum LED'i yanıp söner. */
bool factory_reset_requested(void)
{
    bool led = false;

    if (!port_button_pressed()) {
        return false;
    }
    log_printf("Buton basılı: 5 sn tutulursa fabrika ayarlarına dönülecek");
    for (uint32_t t = 0; t < FACTORY_HOLD_MS; t += FACTORY_BLINK_MS) {
        led = !led;
        port_led_set(PORT_LED_STATUS, led);
        busy_delay_ms(FACTORY_BLINK_MS);
        if (!port_button_pressed()) {
            port_led_set(PORT_LED_STATUS, false);
            log_printf("Buton bırakıldı: fabrika ayarı iptal");
            return false;
        }
    }
    port_led_set(PORT_LED_STATUS, true);
    return true;
}

/** @brief Kullanıcıları ve rol yetkilerini varsayılana döndürür (script'ler korunur). */
void factory_reset_apply(void)
{
    userdb_factory_reset();
    log_printf("Fabrika ayarları yüklendi (kullanıcı: admin/admin123)");
    port_led_set(PORT_LED_STATUS, false);
}
