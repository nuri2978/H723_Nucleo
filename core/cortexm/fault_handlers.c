/**
 * @file    fault_handlers.c
 * @brief   Kalan Cortex-M7 istisna işleyicileri. HardFault/MemManage/BusFault/
 *          UsageFault core/crash.c'dedir (raporlar ve yeniden başlatır).
 */
#include <stddef.h>

#include "cortexm/crash.h"

/** @brief NMI istisnası. */
void NMI_Handler(void)
{
    crash_fatal(CRASH_HARDFAULT, NULL, "NMI", 0);
}

/** @brief Debug monitor istisnası (kullanılmıyor). */
void DebugMon_Handler(void)
{
}
