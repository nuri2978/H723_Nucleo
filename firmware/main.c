/**
 * @file    main.c
 * @brief   Giriş noktası: donanım başlatma, task'ların oluşturulması, zamanlayıcı.
 */
#include <stdbool.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "board.h"
#if !H723_UART_ONLY
#include "auth/session.h"
#include "net/http.h"
#include "net/net_manager.h"
#endif
#include "auth/user_db.h"
#include "core/crash.h"
#include "core/mpu_cache.h"
#include "core/system_clock.h"
#include "gpio/pin_manager.h"
#include "script/script_host.h"
#include "script/script_log.h"
#include "script/script_store.h"
#include "drivers/reset_cause.h"
#include "drivers/rng.h"
#include "sys/clock.h"
#include "sys/console.h"
#include "sys/factory_reset.h"
#include "sys/heartbeat.h"
#include "sys/log.h"
#include "sys/monitor.h"
#include "sys/storage.h"

static bool s_factory_reset;

/* Linker script sembolleri */
extern uint32_t __flash_vectors[];
extern uint32_t _sitcm[], _eitcm[], _siitcm[];
extern uint32_t _sdtcm_bss[], _edtcm_bss[];

/**
 * @brief Startup kodunun kapsamadığı bölümleri hazırlar:
 *        ITCM kodunu flash'tan kopyalar, DTCM .bss'yi sıfırlar.
 */
static void section_init(void)
{
    const size_t itcm_len = (size_t)((uintptr_t)_eitcm - (uintptr_t)_sitcm);
    const size_t dtcm_len = (size_t)((uintptr_t)_edtcm_bss - (uintptr_t)_sdtcm_bss);

    memcpy(_sitcm, _siitcm, itcm_len);
    memset(_sdtcm_bss, 0, dtcm_len);
    __DSB();
    __ISB();
}

/**
 * @brief Kart üzerindeki LED'ler ve B1 butonu için GPIO ayarı.
 */
static void board_gpio_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();

    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    gpio.Pin   = LED3_PIN;
    HAL_GPIO_Init(LED3_PORT, &gpio);
    HAL_GPIO_WritePin(LED3_PORT, LED3_PIN, GPIO_PIN_RESET);

    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pin  = BTN1_PIN;
    HAL_GPIO_Init(BTN1_PORT, &gpio);
}

/**
 * @brief Ağ ve uygulama servislerini başlatan tek seferlik task.
 *        lwIP başlatma zamanlayıcı gerektirdiği için burada yapılır.
 *        UART demo derlemesinde ağ yoktur; yönetim yalnızca terminalden yapılır.
 */
static void app_init_task(void *arg)
{
    (void)arg;
    if (storage_init()) {
        storage_start_task();
    }
    if (s_factory_reset) {
        factory_reset_apply();
    }
    userdb_init();
    script_store_init();
    script_engine_init();

#if !H723_UART_ONLY
    session_init();
    net_init();
    http_server_start();
#endif
    console_start_task();

    userdb_benchmark();
    if (crash_previous() != NULL) {
        log_printf("script: önceki açılış hatayla bittiği için autorun atlandı");
    } else {
        script_engine_autorun();
    }
    log_printf("init: hazır");
    vTaskDelete(NULL);
}

/**
 * @brief Firmware giriş noktası.
 */
int main(void)
{
    section_init();
    SCB->VTOR = (uint32_t)__flash_vectors;
    mpu_cache_init();

    HAL_Init();
    system_clock_init();
    board_gpio_init();
    log_init();
    reset_cause_capture();
    if (crash_report_boot()) {
        reset_cause_override(crash_previous());
    }
    rng_init();
    clock_init();
    s_factory_reset = factory_reset_requested();

    log_printf("H723 firmware %s (%s), %lu MHz, reset: %s", FW_VERSION, FW_BUILD_DATE,
               (unsigned long)(HAL_RCC_GetSysClockFreq() / 1000000UL), reset_cause_str());

    pm_init();
    script_log_init();
    heartbeat_start_task();
    monitor_start_task();
    xTaskCreate(app_init_task, "AppInit", 1280, NULL, 4, NULL);

    vTaskStartScheduler();
    for (;;) { }
}
