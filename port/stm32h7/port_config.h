/**
 * @file    port_config.h
 * @brief   STM32H723ZG / NUCLEO-H723ZG port yapılandırması: flash yerleşimi ve kart.
 *
 * Flash (1 MB, 8 x 128 KB sektör):
 *   0x08000000  sektör 0-1  bootloader (256 KB)
 *   0x08040000  sektör 2-4  uygulama   (384 KB)
 *   0x080A0000  sektör 5-7  ayar deposu: kullanıcılar, script'ler (FlashDB, 384 KB)
 */
#ifndef PORT_CONFIG_H
#define PORT_CONFIG_H

#define PORT_MCU_NAME          "STM32H723ZG"
#define PORT_BOARD_NAME        "NUCLEO-H723ZG"

/* --- Flash yerleşimi ------------------------------------------------------ */
#define PORT_FLASH_BASE        0x08000000UL
#define PORT_FLASH_SIZE        0x00100000UL
#define PORT_BL_SIZE           0x00040000UL
#define PORT_APP_BASE          0x08040000UL
#define PORT_APP_SIZE          0x00060000UL
#define PORT_STORAGE_BASE      0x080A0000UL
#define PORT_STORAGE_SIZE      0x00060000UL
#define PORT_STORAGE_SECTOR    0x00020000UL    /* FlashDB blok boyutu = silme birimi */
#define PORT_FLASH_WRITE_UNIT  32U             /* 256 bit flash kelimesi (ECC) */

/*
 * Bootloader <-> uygulama bayrağı: sistem reset'inde içeriği korunan RAM
 * (SRAM4). Uygulama da aynı adresi kullanır (bkz. core/boot/app_header.h).
 */
#define PORT_BOOT_FLAG_ADDR    0x38000000UL

/* --- RAM ------------------------------------------------------------------ */
#define PORT_RTOS_HEAP_SIZE    (96U * 1024U)   /* FreeRTOS heap'i (task stack'leri) */
/* Hızlı, sıfırlanan RAM bölümü (H7: DTCM). Yoksa boş bırakılır. */
#define PORT_FAST_BSS          __attribute__((section(".dtcm_bss")))
/* Reset'te korunan RAM (crash kaydı). Linker'da bayrağın hemen arkasında. */
#define PORT_NOINIT            __attribute__((section(".crash_rec")))

/* --- Kart ------------------------------------------------------------------ */
#define PORT_CONSOLE_BAUD      115200U         /* ST-Link VCP: USART3 PD8/PD9 */
#define PORT_HEARTBEAT_GPIO    1U              /* LD1 = PB0 (pin yöneticisi port/pin) */
#define PORT_HEARTBEAT_PIN     0U
#define PORT_PIN_PORTS         8U              /* A..H */

/* Lua çevre birimi pin tablosu (tools/gen_pinmap.py ile üretilir) */
#define PORT_PINMAP_HEADER     "pinmap_h723.h"

#endif /* PORT_CONFIG_H */
