/**
 * @file    fault_handlers.c
 * @brief   Cortex-M7 çekirdek istisna işleyicileri.
 *
 * Hata durumunda LD3 (kırmızı) yakılır ve sistem durdurulur; IWDG eklendiğinde
 * buradan reset'e gidilecektir.
 */
#include "board.h"

/**
 * @brief Kurtarılamaz hata: kesmeleri kapatır, kırmızı LED'i yakar ve bekler.
 */
static void fault_halt(void)
{
    __disable_irq();
    LED3_PORT->BSRR = LED3_PIN;
    for (;;) {
        __NOP();
    }
}

/** @brief NMI istisnası. */
void NMI_Handler(void)        { fault_halt(); }
/** @brief Hard fault istisnası. */
void HardFault_Handler(void)  { fault_halt(); }
/** @brief MPU ihlali istisnası. */
void MemManage_Handler(void)  { fault_halt(); }
/** @brief Bus hatası istisnası. */
void BusFault_Handler(void)   { fault_halt(); }
/** @brief Tanımsız komut / hizalama hatası istisnası. */
void UsageFault_Handler(void) { fault_halt(); }
/** @brief Debug monitor istisnası (kullanılmıyor). */
void DebugMon_Handler(void)   { }
