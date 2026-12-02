/**
 * @file    crash.c
 * @brief   Hata raporlayıcı.
 *
 * Hata anında RTOS'a ve HAL'e güvenilemez: çıktı USART3 register'larına
 * doğrudan, bekleyerek yazılır.
 */
#include "core/crash.h"

#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "board.h"
#include "sys/log.h"

#define CRASH_MAGIC 0x43525348UL     /* "CRSH" */

/** @brief SRAM4'te reset'e dayanıklı hata kaydı. */
typedef struct {
    uint32_t magic;
    uint32_t kind;
    uint32_t pc, lr, cfsr, hfsr, bfar, mmfar;
    int32_t  line;
    char     task[16];
    char     where[40];
} crash_record_t;

static crash_record_t s_rec __attribute__((section(".crash_rec")));
static const char    *s_previous;

/** @brief Hata türünün adı. */
static const char *kind_str(uint32_t k)
{
    switch (k) {
    case CRASH_HARDFAULT:      return "HardFault";
    case CRASH_MEMMANAGE:      return "MemManage (MPU)";
    case CRASH_BUSFAULT:       return "BusFault";
    case CRASH_USAGEFAULT:     return "UsageFault";
    case CRASH_STACK_OVERFLOW: return "Stack taşması";
    case CRASH_ASSERT:         return "Assert";
    default:                   return "?";
    }
}

/** @brief Kesmesiz, bekleyerek UART'a metin yazar. */
static void raw_puts(const char *s)
{
    for (; *s != '\0'; s++) {
        if (*s == '\n') {
            while ((CONSOLE_UART->ISR & USART_ISR_TXE_TXFNF) == 0U) { }
            CONSOLE_UART->TDR = '\r';
        }
        while ((CONSOLE_UART->ISR & USART_ISR_TXE_TXFNF) == 0U) { }
        CONSOLE_UART->TDR = (uint8_t)*s;
    }
    while ((CONSOLE_UART->ISR & USART_ISR_TC) == 0U) { }
}

/** @brief Kaydı okunabilir biçimde yazar. */
static void print_record(const crash_record_t *r, const char *title)
{
    char buf[200];

    snprintf(buf, sizeof buf,
             "\n*** %s: %s | task '%s' | %s:%ld\n"
             "*** PC %08lX LR %08lX CFSR %08lX HFSR %08lX BFAR %08lX MMFAR %08lX\n",
             title, kind_str(r->kind), r->task, r->where, (long)r->line,
             (unsigned long)r->pc, (unsigned long)r->lr, (unsigned long)r->cfsr,
             (unsigned long)r->hfsr, (unsigned long)r->bfar, (unsigned long)r->mmfar);
    raw_puts(buf);
}

/** @brief Ölümcül hata işleyicisi. */
void crash_fatal(crash_kind_t kind, const uint32_t *frame, const char *where, int line)
{
    __disable_irq();
    LED3_PORT->BSRR = LED3_PIN;

    memset(&s_rec, 0, sizeof s_rec);
    s_rec.magic = CRASH_MAGIC;
    s_rec.kind  = (uint32_t)kind;
    s_rec.line  = line;
    s_rec.cfsr  = SCB->CFSR;
    s_rec.hfsr  = SCB->HFSR;
    s_rec.bfar  = SCB->BFAR;
    s_rec.mmfar = SCB->MMFAR;
    if (frame != NULL) {
        s_rec.lr = frame[5];
        s_rec.pc = frame[6];
    }
    if (where != NULL) {
        strncpy(s_rec.where, where, sizeof s_rec.where - 1U);
    }
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) {
        strncpy(s_rec.task, pcTaskGetName(NULL), sizeof s_rec.task - 1U);
    }
    print_record(&s_rec, "HATA");
    raw_puts("*** Sistem yeniden başlatılıyor...\n");
    for (volatile uint32_t i = 0; i < 2000000U; i++) { }   /* UART boşalsın */
    SCB_CleanDCache();          /* SRAM4 cache'li: kayıt reset'ten önce RAM'e yazılmalı */
    NVIC_SystemReset();
    for (;;) { }
}

/** @brief Önceki açılıştaki hatayı raporlar. */
bool crash_report_boot(void)
{
    if (s_rec.magic != CRASH_MAGIC) {
        return false;
    }
    s_rec.task[sizeof s_rec.task - 1U] = '\0';
    s_rec.where[sizeof s_rec.where - 1U] = '\0';
    print_record(&s_rec, "ÖNCEKİ AÇILIŞ HATAYLA BİTTİ");
    s_previous = kind_str(s_rec.kind);
    s_rec.magic = 0;
    return true;
}

/** @brief Önceki hata türü ya da NULL. */
const char *crash_previous(void)
{
    return s_previous;
}

/* ======================================================================== */
/*  Çekirdek istisnaları: yığın çerçevesini bulup crash_fatal'a ilet          */
/* ======================================================================== */

/** @brief C tarafı: istisna türüne göre raporlar. */
__attribute__((used)) static void fault_entry(uint32_t *frame, uint32_t kind)
{
    crash_fatal((crash_kind_t)kind, frame, NULL, 0);
}

/**
 * @brief Ortak giriş: EXC_RETURN bit 2'ye göre MSP ya da PSP'yi seçer.
 */
#define FAULT_HANDLER(name, kind)                                   \
    __attribute__((naked)) void name(void)                          \
    {                                                               \
        __asm volatile(                                             \
            "tst lr, #4      \n"                                    \
            "ite eq          \n"                                    \
            "mrseq r0, msp   \n"                                    \
            "mrsne r0, psp   \n"                                    \
            "mov r1, %0      \n"                                    \
            "b fault_entry   \n" :: "i"(kind));                     \
    }

/** @brief Hard fault. */      FAULT_HANDLER(HardFault_Handler, CRASH_HARDFAULT)
/** @brief MPU ihlali. */      FAULT_HANDLER(MemManage_Handler, CRASH_MEMMANAGE)
/** @brief Bus hatası. */      FAULT_HANDLER(BusFault_Handler, CRASH_BUSFAULT)
/** @brief Kullanım hatası. */ FAULT_HANDLER(UsageFault_Handler, CRASH_USAGEFAULT)
