/**
 * @file    mpu_cache.c
 * @brief   MPU ve cache ayarları.
 *
 * Bölge 0: 0x60000000-0xDFFFFFFF erişimsiz (spekülatif okuma koruması, AN4838)
 * Bölge 1: D2 SRAM (0x30000000, 32 KB) normal bellek, cache'siz -> ETH DMA alanı
 */
#include "core/mpu_cache.h"
#include "stm32h7xx_hal.h"

/**
 * @brief Tek bir MPU bölgesini verilen parametrelerle yapılandırır.
 */
static void mpu_region(uint8_t number, uint32_t base, uint8_t size, uint8_t srd,
                       uint8_t access, uint8_t tex, uint8_t cacheable, uint8_t xn)
{
    MPU_Region_InitTypeDef r = {0};

    r.Enable           = MPU_REGION_ENABLE;
    r.Number           = number;
    r.BaseAddress      = base;
    r.Size             = size;
    r.SubRegionDisable = srd;
    r.AccessPermission = access;
    r.TypeExtField     = tex;
    r.IsCacheable      = cacheable;
    r.IsBufferable     = MPU_ACCESS_NOT_BUFFERABLE;
    r.IsShareable      = MPU_ACCESS_SHAREABLE;
    r.DisableExec      = xn;
    HAL_MPU_ConfigRegion(&r);
}

/**
 * @brief MPU bölgelerini kurar ve I-cache / D-cache'i etkinleştirir.
 */
void mpu_cache_init(void)
{
    HAL_MPU_Disable();

    mpu_region(MPU_REGION_NUMBER0, 0x00000000UL, MPU_REGION_SIZE_4GB, 0x87,
               MPU_REGION_NO_ACCESS, MPU_TEX_LEVEL0, MPU_ACCESS_NOT_CACHEABLE,
               MPU_INSTRUCTION_ACCESS_DISABLE);

    mpu_region(MPU_REGION_NUMBER1, 0x30000000UL, MPU_REGION_SIZE_32KB, 0x00,
               MPU_REGION_FULL_ACCESS, MPU_TEX_LEVEL1, MPU_ACCESS_NOT_CACHEABLE,
               MPU_INSTRUCTION_ACCESS_DISABLE);

    HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);

    SCB_EnableICache();
    SCB_EnableDCache();
}

/**
 * @brief Aralığı 32 baytlık cache satırlarına genişletip D-cache'i temizler.
 */
void dcache_clean_range(const void *addr, size_t len)
{
    uintptr_t start = (uintptr_t)addr & ~(uintptr_t)31U;
    uintptr_t end   = ((uintptr_t)addr + len + 31U) & ~(uintptr_t)31U;

    SCB_CleanDCache_by_Addr((uint32_t *)start, (int32_t)(end - start));
}
