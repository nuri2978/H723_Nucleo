/**
 * @file    fal_cfg.h
 * @brief   FlashDB FAL: flash cihazı ve bölüm tablosu.
 *
 * Tek bölüm: "kvdb" = PORT_STORAGE_BASE/PORT_STORAGE_SIZE (port_config.h).
 */
#ifndef FAL_CFG_H
#define FAL_CFG_H

#include <stddef.h>
#include <stdint.h>

#include "FreeRTOS.h"

void storage_printf(const char *fmt, ...);

#define FAL_PRINTF      storage_printf
#define FAL_MALLOC      pvPortMalloc
#define FAL_FREE        vPortFree
#define FAL_DEBUG       0

#define FAL_PART_HAS_TABLE_CFG

extern const struct fal_flash_dev g_flash_storage_dev;

#define FAL_FLASH_DEV_TABLE { &g_flash_storage_dev }

#define FAL_PART_TABLE                                                        \
{                                                                             \
    { FAL_PART_MAGIC_WORD, "kvdb", "onchip", 0, PORT_STORAGE_SIZE, 0 },      \
}

#endif /* FAL_CFG_H */
