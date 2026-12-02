/**
 * @file    app_header.h
 * @brief   Bootloader ile uygulama arasındaki ortak sözleşme.
 *
 * Uygulama imajının 0x400 ofsetinde (vektör tablosundan hemen sonra) bir başlık
 * bulunur. tools/app_image.py derleme sonrası boyut ve CRC32 alanlarını doldurur.
 * Bootloader açılışta bu başlığı doğrular; geçersiz imajı asla başlatmaz.
 *
 * CRC32 (zlib/IEEE): imajın [0, size) aralığı üzerinden, başlıktaki crc32 alanı
 * sıfır kabul edilerek hesaplanır.
 */
#ifndef APP_HEADER_H
#define APP_HEADER_H

#include <stdint.h>

#define BL_FLASH_BASE          0x08000000UL
#define APP_FLASH_BASE         0x08020000UL      /* sektör 1 */
#define APP_FLASH_MAX_SIZE     0x00080000UL      /* sektör 1-4, 512 KB */
#define APP_FIRST_SECTOR       1U
#define APP_SECTOR_COUNT       4U

#define APP_HEADER_OFFSET      0x400UL
#define APP_HEADER_MAGIC       0x33323748UL      /* "H723" */
#define APP_HDR_FLAG_NO_CRC    0x00000001UL      /* debug: CRC kontrolü yapılmaz */

/** @brief Uygulama imaj başlığı (32 bayt). */
typedef struct {
    uint32_t magic;
    uint32_t flags;
    uint32_t size;          /* imajın toplam boyutu (bayt) */
    uint32_t crc32;
    char     version[16];
} app_header_t;

#define APP_HEADER_CRC_OFFSET  (APP_HEADER_OFFSET + 12U)

/* ---------------------------------------------------------------------------
 * Uygulama -> bootloader güncelleme isteği.
 * SRAM4 (0x38000000) sistem reset'inde içeriğini korur (POR'da korumaz).
 * ------------------------------------------------------------------------- */
#define BOOT_FLAG_ADDR         0x38000000UL
#define BOOT_FLAG_MAGIC        0x55504454UL      /* "UPDT" */

/** @brief SRAM4'teki bayrak yapısı. */
typedef struct {
    uint32_t magic;
    uint32_t magic_inv;
} boot_flag_t;

#define BOOT_FLAG ((volatile boot_flag_t *)BOOT_FLAG_ADDR)

#endif /* APP_HEADER_H */
