/**
 * @file    bl_hw.h
 * @brief   Bootloader donanım katmanı: saat, UART (ST-Link VCP), LED, flash.
 */
#ifndef BL_HW_H
#define BL_HW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief HAL, HSI 64 MHz saat, USART3 115200-8N1 ve LD2'yi hazırlar. */
void bl_hw_init(void);

/** @brief UART'tan bir bayt; zaman aşımında -1. */
int bl_uart_getc(uint32_t timeout_ms);

/** @brief UART'a bir bayt. */
void bl_uart_putc(uint8_t c);

/** @brief UART'a metin ("\n" -> "\r\n"). */
void bl_puts(const char *s);

/** @brief printf biçimli UART çıktısı. */
void bl_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/** @brief LD2'yi ters çevirir (bekleme göstergesi). */
void bl_led_toggle(void);

/** @brief Uygulama bölgesindeki bir sektörü siler (1..4). */
bool bl_flash_erase_sector(uint32_t sector);

/**
 * @brief 32 baytlık flash kelimesi yazar ve doğrular.
 * @param addr 32 bayt hizalı adres (uygulama bölgesinde)
 */
bool bl_flash_write_word(uint32_t addr, const uint8_t data[32]);

/** @brief Çevre birimlerini sıfırlayıp uygulamaya atlar (geri dönmez). */
void bl_jump_to_app(uint32_t base) __attribute__((noreturn));

#endif /* BL_HW_H */
