/**
 * @file    app_slot.h
 * @brief   Uygulama alanı: imaj doğrulama, başlatma, silme ve YMODEM ile güncelleme.
 */
#ifndef APP_SLOT_H
#define APP_SLOT_H

#include <stdbool.h>
#include <stdint.h>

#include "boot/app_header.h"
#include "boot/ymodem.h"

/** @brief Uygulama alanının durumu. */
typedef enum {
    APP_VALID = 0,      /* başlatılabilir */
    APP_EMPTY,          /* alan silinmiş */
    APP_BAD_HEADER,     /* 0x400'de başlık yok */
    APP_BAD_SIZE,       /* boyut alana sığmıyor */
    APP_BAD_VECTORS,    /* MSP / Reset_Handler mantıksız */
    APP_BAD_CRC         /* imaj bozuk */
} app_state_t;

/** @brief Uygulama bilgisi. */
typedef struct {
    app_state_t state;
    uint32_t    size;
    uint32_t    crc32;
    bool        no_crc;             /* debug derlemesi: CRC denetlenmedi */
    char        version[17];
} app_info_t;

/** @brief Uygulama alanını denetler (CRC dahil). */
app_state_t app_slot_check(app_info_t *info);

/** @brief Durumun Türkçe açıklaması. */
const char *app_state_str(app_state_t s);

/**
 * @brief Açılışın en başında çağrılır: bootloader'ın kendine bıraktığı
 *        "uygulamaya atla" isteği varsa ve imaj geçerliyse atlar (dönmez).
 * @return Uygulama "bootloader'da kal" istediyse true
 */
bool app_slot_early_boot(void);

/** @brief İsteği yazıp sistemi yeniden başlatır; reset sonrası uygulama açılır. */
void app_slot_start(void) __attribute__((noreturn));

/** @brief Uygulama alanını tamamen siler. */
int app_slot_erase(void);

/** @brief YMODEM aktarımında karakter G/Ç'si (konsol). */
typedef struct {
    int  (*getc)(uint32_t timeout_ms);
    void (*putc)(uint8_t c);
} app_slot_io_t;

/**
 * @brief YMODEM ile imzalı .bin alır, doğrudan flash'a yazar. Alan önceden
 *        app_slot_erase ile silinmiş olmalıdır (silme gönderici beklerken yapılmasın).
 * @param[out] info Bitince imaj bilgisi
 * @param[out] err  YMODEM sonucu
 * @return Yeni imaj geçerliyse true
 */
bool app_slot_update(const app_slot_io_t *io, uint32_t start_timeout_s, app_info_t *info, ym_result_t *err);

#endif /* APP_SLOT_H */
