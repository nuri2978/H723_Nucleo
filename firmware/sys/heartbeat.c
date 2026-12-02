/**
 * @file    heartbeat.c
 * @brief   Heartbeat task'ı: LD1'i 500 ms aralıkla yakıp söndürür.
 */
#include "sys/heartbeat.h"

#include "FreeRTOS.h"
#include "task.h"
#include "board.h"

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

    xTaskCreate(heartbeat_task, "Heartbeat", 128, NULL, 1, NULL);
}

/**
 * @brief Heartbeat durumunu değiştirir.
 */
bool heartbeat_set_enabled(bool enable)
{
    s_enabled = enable;
    if (!enable) {
        led_set(false);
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
