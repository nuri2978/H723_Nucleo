/**
 * @file    freertos_hooks.c
 * @brief   FreeRTOS kancaları, DTCM heap'i ve çalışma süresi sayacı (DWT).
 */
#include "FreeRTOS.h"
#include "task.h"
#include "stm32h7xx_hal.h"
#include "board.h"
#include "sys/log.h"
#include "core/crash.h"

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
    const char *base = file;

    for (const char *p = file; p != NULL && *p != '\0'; p++) {
        if (*p == '/') {
            base = p + 1;               /* yalnızca dosya adı */
        }
    }
    crash_fatal(CRASH_ASSERT, NULL, base, line);
}

/**
 * @brief Bir task stack'i taştığında FreeRTOS tarafından çağrılır.
 */
void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void)task;
    crash_fatal(CRASH_STACK_OVERFLOW, NULL, name, 0);
}

/**
 * @brief pvPortMalloc başarısız olduğunda çağrılır.
 */
void vApplicationMallocFailedHook(void)
{
    log_printf("HATA: FreeRTOS heap tükendi");
}
