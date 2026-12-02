/**
 * @file    FreeRTOSConfig.h
 * @brief   FreeRTOS çekirdek ayarları (Cortex-M4F/M7, tüm portlar için ortak).
 *
 * Porta özgü değerler port_config.h'ten gelir (heap boyutu).
 *
 * Öncelik planı (0 = en düşük):
 *   6  Tmr Svc       4  Storage
 *   2  Console, Monitor  1  Heartbeat, ScriptTask
 */
#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

#include <stdint.h>

#include "port_config.h"

extern uint32_t SystemCoreClock;
void     app_assert_failed(const char *file, int line);
void     runtime_stats_init(void);
uint32_t runtime_stats_now(void);

/* --- Zamanlayıcı ---------------------------------------------------------- */
#define configUSE_PREEMPTION                    1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 1
#define configUSE_TICKLESS_IDLE                 0
#define configCPU_CLOCK_HZ                      (SystemCoreClock)
#define configTICK_RATE_HZ                      1000
#define configMAX_PRIORITIES                    8
#define configMINIMAL_STACK_SIZE                256          /* word */
#define configMAX_TASK_NAME_LEN                 16
#define configTICK_TYPE_WIDTH_IN_BITS           TICK_TYPE_WIDTH_32_BITS
#define configIDLE_SHOULD_YIELD                 1
#define configUSE_TASK_NOTIFICATIONS            1
#define configTASK_NOTIFICATION_ARRAY_ENTRIES   2
#define configUSE_MUTEXES                       1
#define configUSE_RECURSIVE_MUTEXES             1
#define configUSE_COUNTING_SEMAPHORES           1
#define configQUEUE_REGISTRY_SIZE               8
#define configUSE_QUEUE_SETS                    0
#define configUSE_TIME_SLICING                  1
#define configUSE_NEWLIB_REENTRANT              0
#define configNUM_THREAD_LOCAL_STORAGE_POINTERS 2
#define configSTACK_DEPTH_TYPE                  uint32_t
#define configUSE_MINI_LIST_ITEM                1

/* --- Bellek ----------------------------------------------------------------
 * Heap DTCM'de durur (configAPPLICATION_ALLOCATED_HEAP, bkz. freertos_hooks.c).
 * Task stack'leri buradan ayrılır; DTCM'e DMA erişemez. */
#define configSUPPORT_STATIC_ALLOCATION         0
#define configSUPPORT_DYNAMIC_ALLOCATION        1
#define configTOTAL_HEAP_SIZE                   ((size_t)PORT_RTOS_HEAP_SIZE)
#define configAPPLICATION_ALLOCATED_HEAP        1

/* --- Kancalar ----------------------------------------------------------- */
#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     0
#define configCHECK_FOR_STACK_OVERFLOW          2
#define configUSE_MALLOC_FAILED_HOOK            1
#define configUSE_DAEMON_TASK_STARTUP_HOOK      0

/* --- İstatistik: task CPU yüzdeleri için DWT CYCCNT ------------------------
 * 32 bit sayaç 550 MHz'de ~7.8 sn'de taşar. Monitor task'ı 1 sn'de bir
 * örnek aldığı için farklar (mod 2^32) doğru kalır. */
#define configGENERATE_RUN_TIME_STATS           1
#define configUSE_TRACE_FACILITY                1
#define configUSE_STATS_FORMATTING_FUNCTIONS    0
#define portCONFIGURE_TIMER_FOR_RUN_TIME_STATS() runtime_stats_init()
#define portGET_RUN_TIME_COUNTER_VALUE()         runtime_stats_now()

/* --- Yazılım zamanlayıcıları -------------------------------------------- */
#define configUSE_TIMERS                        1
#define configTIMER_TASK_PRIORITY               6
#define configTIMER_QUEUE_LENGTH                10
#define configTIMER_TASK_STACK_DEPTH            512

/* --- API seçimleri ------------------------------------------------------ */
#define INCLUDE_vTaskPrioritySet                1
#define INCLUDE_uxTaskPriorityGet               1
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_xTaskDelayUntil                 1
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_xTaskGetSchedulerState          1
#define INCLUDE_xTaskGetCurrentTaskHandle       1
#define INCLUDE_uxTaskGetStackHighWaterMark     1
#define INCLUDE_eTaskGetState                   1
#define INCLUDE_xTaskGetIdleTaskHandle          1
#define INCLUDE_xTimerPendFunctionCall          1
#define INCLUDE_xSemaphoreGetMutexHolder        1
#define INCLUDE_xTaskGetHandle                  1

/* --- Kesme öncelikleri (STM32: 4 bit) ----------------------------------
 * FreeRTOS API'si çağıran ISR'lar öncelik >= 5 (sayısal) olmalı. */
#define configPRIO_BITS                              4
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY      15
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY 5
#define configKERNEL_INTERRUPT_PRIORITY      (configLIBRARY_LOWEST_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))
#define configMAX_SYSCALL_INTERRUPT_PRIORITY (configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))

#define configASSERT(x) do { if (!(x)) app_assert_failed(__FILE__, __LINE__); } while (0)

/* CMSIS isimleriyle eşleme (SysTick FreeRTOS'a ait; HAL tick'i port'ta ayrı bir timer'da) */
#define vPortSVCHandler     SVC_Handler
#define xPortPendSVHandler  PendSV_Handler
#define xPortSysTickHandler SysTick_Handler

#endif /* FREERTOS_CONFIG_H */
