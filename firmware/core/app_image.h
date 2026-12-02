/**
 * @file    app_image.h
 * @brief   Uygulama imaj başlığı ve bootloader'a geçiş.
 */
#ifndef APP_IMAGE_H
#define APP_IMAGE_H

#include <stdbool.h>

#include "app_header.h"

extern const app_header_t g_app_header;

/**
 * @brief SRAM4'e güncelleme isteği yazar ve reset atar; bootloader menüde kalır.
 * @return Bootloader'sız derlemede false (geri döner); aksi halde dönmez
 */
bool app_request_update(void);

#endif /* APP_IMAGE_H */
