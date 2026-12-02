/**
 * @file    freertos_hooks.c
 * @brief   FreeRTOS kancaları, heap ve çalışma süresi sayacı (port_cycles).
 */
#include "FreeRTOS.h"
#include "task.h"
#include "port.h"
#include "sys/log.h"
#include "cortexm/crash.h"

/* FreeRTOS heap'i portun hızlı RAM'inde (H7: DTCM, F4: CCM). */
PORT_FAST_BSS uint8_t ucHeap[configTOTAL_HEAP_SIZE] __attribute__((aligned(8)));

/** @brief Run-time stats kaynağı: sayaç port_init'te başlatılmıştır. */
void runtime_stats_init(void)
{
}

/** @brief Anlık CPU çevrim sayısı. */
uint32_t runtime_stats_now(void)
{
    return port_cycles();
}

/**
 * @brief configASSERT başarısız olduğunda çağrılır.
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
