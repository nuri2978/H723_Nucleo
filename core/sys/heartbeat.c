/**
 * @file    heartbeat.c
 * @brief   Heartbeat task'ı: kart LED'ini 500 ms aralıkla yakıp söndürür.
 */
#include "sys/heartbeat.h"

#include "FreeRTOS.h"
#include "task.h"
#include "gpio/pin_manager.h"
#include "port.h"

#define HB_PORT_INDEX PORT_HEARTBEAT_GPIO
#define HB_PIN_INDEX  PORT_HEARTBEAT_PIN

#define HEARTBEAT_PERIOD_MS 500U

static volatile bool s_enabled = true;

/** @brief Heartbeat LED'ini sürer (port katmanı). */
static void led_set(bool on)
{
    port_led_set(PORT_LED_HEARTBEAT, on);
}

/**
 * @brief Task gövdesi: etkinse LED'i ters çevirir.
 */
static void heartbeat_task(void *arg)
{
    bool on = false;

    (void)arg;
    for (;;) {
        if (s_enabled) {
            on = !on;
            led_set(on);
        }
        vTaskDelay(pdMS_TO_TICKS(HEARTBEAT_PERIOD_MS));
    }
}

/**
 * @brief LED pinini sistem sahipliğine alır ve task'ı oluşturur
 *        (pin port_init'te çıkış yapılmıştır).
 */
void heartbeat_start_task(void)
{
    (void)pm_set_system(HB_PORT_INDEX, HB_PIN_INDEX, true);
    xTaskCreate(heartbeat_task, "Heartbeat", 128, NULL, 1, NULL);
}

/**
 * @brief Heartbeat durumunu değiştirir; LD1'in sahipliğini pin yöneticisinde
 *        SYSTEM <-> NONE arasında taşır. LD1 script'teyse başlatılamaz.
 */
bool heartbeat_set_enabled(bool enable)
{
    if (enable == s_enabled) {
        return true;
    }
    if (enable) {
        if (pm_set_system(HB_PORT_INDEX, HB_PIN_INDEX, true) != PM_OK) {
            return false;
        }
        s_enabled = true;
    } else {
        s_enabled = false;
        led_set(false);
        (void)pm_set_system(HB_PORT_INDEX, HB_PIN_INDEX, false);
    }
    return true;
}

/**
 * @brief Heartbeat'in çalışıp çalışmadığını döndürür.
 */
bool heartbeat_is_enabled(void)
{
    return s_enabled;
}
