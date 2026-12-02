/**
 * @file    mpu_cache.h
 * @brief   MPU bölgeleri ve L1 cache yapılandırması.
 */
#ifndef MPU_CACHE_H
#define MPU_CACHE_H

#include <stddef.h>
#include <stdint.h>

/**
 * @brief MPU bölgelerini kurar (D2 SRAM cache'siz) ve I/D cache'i açar.
 */
void mpu_cache_init(void);

/**
 * @brief Bir bellek aralığını D-cache'ten RAM'e yazar (DMA okumadan önce).
 * @param addr Başlangıç adresi (hizalı olması gerekmez)
 * @param len  Bayt sayısı
 */
void dcache_clean_range(const void *addr, size_t len);

#endif /* MPU_CACHE_H */
