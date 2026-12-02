/**
 * @file    heartbeat.c
 * @brief   Heartbeat task'ı: LD1'i 500 ms aralıkla yakıp söndürür.
 */
#include "sys/heartbeat.h"

#include "FreeRTOS.h"
#include "task.h"
#include "board.h"
#include "gpio/pin_manager.h"

#define HB_PORT_INDEX 1U        /* PB */
#define HB_PIN_INDEX  0U        /* PB0 = LD1 */

#define HEARTBEAT_PERIOD_MS 500U

static volatile bool s_enabled = true;

/**
 * @brief LED'i doğrudan BSRR ile sürer (atomik).
 */
static void led_set(bool on)
{
    LED1_PORT->BSRR = on ? LED1_PIN : ((uint32_t)LED1_PIN << 16);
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
 * @brief LD1 pinini çıkış yapar ve task'ı oluşturur.
 */
void heartbeat_start_task(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOB_CLK_ENABLE();
    gpio.Pin   = LED1_PIN;
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(LED1_PORT, &gpio);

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
