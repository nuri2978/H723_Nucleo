/**
 * @file    factory_reset.c
 * @brief   Fabrika ayarlarına dönüş.
 */
#include "sys/factory_reset.h"

#include "board.h"
#include "auth/user_db.h"
#include "sys/log.h"
#include "sys/storage.h"

#define FACTORY_HOLD_MS   5000U
#define FACTORY_BLINK_MS  100U

/** @brief LD2 (sarı) pinini çıkış yapar. */
static void led2_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOE_CLK_ENABLE();
    gpio.Pin   = LED2_PIN;
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(LED2_PORT, &gpio);
}

/** @brief B1 basılı mı (aktif yüksek)? */
static bool button_pressed(void)
{
    return HAL_GPIO_ReadPin(BTN1_PORT, BTN1_PIN) == GPIO_PIN_SET;
}

/** @brief Butonu 5 sn izler. */
bool factory_reset_requested(void)
{
    if (!button_pressed()) {
        return false;
    }
    led2_init();
    log_printf("B1 basılı: 5 sn tutulursa fabrika ayarlarına dönülecek");
    for (uint32_t t = 0; t < FACTORY_HOLD_MS; t += FACTORY_BLINK_MS) {
        HAL_GPIO_TogglePin(LED2_PORT, LED2_PIN);
        HAL_Delay(FACTORY_BLINK_MS);
        if (!button_pressed()) {
            HAL_GPIO_WritePin(LED2_PORT, LED2_PIN, GPIO_PIN_RESET);
            log_printf("B1 bırakıldı: fabrika ayarı iptal");
            return false;
        }
    }
    HAL_GPIO_WritePin(LED2_PORT, LED2_PIN, GPIO_PIN_SET);
    return true;
}

/** @brief Kalıcı ayarları siler ve varsayılan kullanıcıları oluşturur. */
void factory_reset_apply(void)
{
    (void)storage_delete("cfg/net.json");
    userdb_factory_reset();
#if H723_UART_ONLY
    log_printf("Fabrika ayarları yüklendi (kullanıcı: admin/admin123)");
#else
    log_printf("Fabrika ayarları yüklendi (ağ: 192.168.10.50, kullanıcı: admin/admin123)");
#endif
    HAL_GPIO_WritePin(LED2_PORT, LED2_PIN, GPIO_PIN_RESET);
}
