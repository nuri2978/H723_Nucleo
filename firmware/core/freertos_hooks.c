/**
 * @file    freertos_hooks.c
 * @brief   FreeRTOS kancaları, DTCM heap'i ve çalışma süresi sayacı (DWT).
 */
#include "FreeRTOS.h"
#include "task.h"
#include "stm32h7xx_hal.h"
#include "board.h"
#include "sys/log.h"

/* FreeRTOS heap'i DTCM'de: task stack'leri tek çevrimde erişilir. */
uint8_t ucHeap[configTOTAL_HEAP_SIZE] __attribute__((section(".dtcm_bss"), aligned(8)));

/**
 * @brief DWT çevrim sayacını etkinleştirir (run-time stats kaynağı).
 */
void runtime_stats_init(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->LAR = 0xC5ACCE55UL;          /* Cortex-M7 DWT kilidini aç */
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

/**
 * @brief Anlık CPU çevrim sayısını döndürür.
 */
uint32_t runtime_stats_now(void)
{
    return DWT->CYCCNT;
}

/**
 * @brief configASSERT / lwIP assert başarısız olduğunda çağrılır.
 */
void app_assert_failed(const char *file, int line)
{
    taskDISABLE_INTERRUPTS();
    LED3_PORT->BSRR = LED3_PIN;
    (void)file;
    (void)line;
    for (;;) {
        __NOP();
    }
}

/**
 * @brief Bir task stack'i taştığında FreeRTOS tarafından çağrılır.
 */
void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void)task;
    app_assert_failed(name, 0);
}

/**
 * @brief pvPortMalloc başarısız olduğunda çağrılır.
 */
void vApplicationMallocFailedHook(void)
{
    log_printf("HATA: FreeRTOS heap tükendi");
}
