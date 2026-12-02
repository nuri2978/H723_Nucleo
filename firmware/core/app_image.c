/**
 * @file    app_image.c
 * @brief   Bootloader için uygulama imaj başlığı ve güncelleme isteği.
 *
 * Başlık linker tarafından imajın 0x400 ofsetine yerleştirilir. Derlenen ELF'te
 * APP_HDR_FLAG_NO_CRC set'tir (debugger ile yüklenen imaj da açılabilsin);
 * tools/app_image.py imzalanmış .bin/.hex üretirken boyut ve CRC'yi yazıp
 * bu bayrağı temizler.
 */
#include "core/app_image.h"

#include "stm32h7xx_hal.h"

__attribute__((section(".app_header"), used))
const app_header_t g_app_header = {
    .magic   = APP_HEADER_MAGIC,
    .flags   = APP_HDR_FLAG_NO_CRC,
    .size    = 0,
    .crc32   = 0,
    .version = FW_VERSION,
};

/** @brief Bootloader varsa güncelleme bayrağını yazıp sistemi yeniden başlatır. */
bool app_request_update(void)
{
#if H723_WITH_BOOTLOADER
    BOOT_FLAG->magic     = BOOT_FLAG_MAGIC;
    BOOT_FLAG->magic_inv = ~BOOT_FLAG_MAGIC;
    SCB_CleanDCache();          /* SRAM4 cache'li: bayrak reset'ten önce RAM'e yazılmalı */
    __DSB();
    NVIC_SystemReset();
    return true;
#else
    return false;
#endif
}
