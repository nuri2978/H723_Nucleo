/**
 * @file    app_header.h
 * @brief   Bootloader ile uygulama arasındaki ortak sözleşme.
 *
 * Bu dosya uygulama projelerine de kopyalanabilir: yalnızca <stdint.h> ve
 * port_config.h'e (PORT_APP_BASE, PORT_BOOT_FLAG_ADDR) bağlıdır.
 *
 * Uygulama imajı (PORT_APP_BASE):
 *   0x000  vektör tablosu (ilk kelime: başlangıç MSP, ikinci: Reset_Handler)
 *   0x400  app_header_t (32 bayt)
 *
 * tools/app_image.py derleme sonrası boyut ve CRC32 alanlarını doldurur.
 * CRC32 (zlib/IEEE): imajın [0, size) aralığı üzerinden, başlıktaki crc32 alanı
 * sıfır kabul edilerek hesaplanır. Bootloader geçersiz imajı asla başlatmaz.
 */
#ifndef APP_HEADER_H
#define APP_HEADER_H

#include <stdint.h>

#include "port_config.h"

#define APP_HEADER_OFFSET      0x400UL
#define APP_HEADER_MAGIC       0x31505041UL      /* "APP1" */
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
 * Reset'e dayanıklı istek kelimesi (PORT_BOOT_FLAG_ADDR, sistem reset'inde
 * içeriği korunan RAM). Güç kesilince kaybolur; bu durumda normal açılış olur.
 *
 *   BOOT_REQ_STAY : uygulama -> bootloader: "geri sayım yapma, menüde kal"
 *   BOOT_REQ_JUMP : bootloader -> kendisi: "reset'ten hemen sonra uygulamaya atla"
 * ------------------------------------------------------------------------- */
#define BOOT_REQ_STAY          0x59415453UL      /* "STAY" */
#define BOOT_REQ_JUMP          0x504D554AUL      /* "JUMP" */

/** @brief İstek kelimesi ve doğrulaması (bozuk RAM içeriği istek sayılmaz). */
typedef struct {
    uint32_t req;
    uint32_t req_inv;
} boot_flag_t;

#define BOOT_FLAG ((volatile boot_flag_t *)PORT_BOOT_FLAG_ADDR)

#endif /* APP_HEADER_H */
