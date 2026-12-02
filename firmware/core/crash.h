/**
 * @file    crash.h
 * @brief   Hata raporlayıcı: HardFault / stack taşması / assert durumunda nedeni
 *          UART'a yazar, SRAM4'e kaydeder ve sistemi yeniden başlatır.
 *
 * SRAM4 sistem reset'inde içeriğini korur; bir sonraki açılışta kayıt loglanır
 * ve autorun script'i atlanır (hatalı script yeniden başlatma döngüsüne sokmasın).
 */
#ifndef CRASH_H
#define CRASH_H

#include <stdbool.h>
#include <stdint.h>

/** @brief Hata türleri. */
typedef enum {
    CRASH_NONE = 0,
    CRASH_HARDFAULT,
    CRASH_MEMMANAGE,
    CRASH_BUSFAULT,
    CRASH_USAGEFAULT,
    CRASH_STACK_OVERFLOW,
    CRASH_ASSERT
} crash_kind_t;

/**
 * @brief Ölümcül hata: raporlar, kaydeder ve reset atar (dönmez).
 * @param frame İstisna yığın çerçevesi (r0-r3, r12, lr, pc, xpsr) ya da NULL
 * @param where Dosya ya da task adı (NULL olabilir)
 */
void crash_fatal(crash_kind_t kind, const uint32_t *frame, const char *where, int line)
    __attribute__((noreturn));

/**
 * @brief Açılışta önceki hata kaydını loglar ve temizler. log_init'ten sonra çağrılır.
 * @return Önceki açılış bir hatayla bittiyse true
 */
bool crash_report_boot(void);

/** @brief Önceki açılış hatayla bittiyse hata türünün adı, değilse NULL. */
const char *crash_previous(void);

#endif /* CRASH_H */
