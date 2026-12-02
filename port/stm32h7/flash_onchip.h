/**
 * @file    flash_onchip.h
 * @brief   Dahili flash'ın depolama bölgesi için silme/yazma sürücüsü.
 *
 * H723 tek bankalıdır: silme/yazma sürerken flash'tan okuma (kod dahil) bekletilir.
 * Bu yüzden işlem döngüsü ITCM'den, kesmeler kapalıyken çalışır. Kaçırılan
 * süre DWT ile ölçülüp FreeRTOS ve HAL tick'lerine geri eklenir.
 */
#ifndef FLASH_ONCHIP_H
#define FLASH_ONCHIP_H

#include <stddef.h>
#include <stdint.h>

#define FLASH_WORD_SIZE     32U         /* 256 bit, ECC birimi */

/**
 * @brief Depolama bölgesinde bir sektörü siler.
 * @param addr Sektör başlangıç adresi (FLASH_STORAGE_ADDR..)
 * @return 0 başarılı, <0 hata
 */
int flash_erase_sector(uint32_t addr);

/**
 * @brief 32 baytlık flash kelimeleri yazar. addr 32 bayt hizalı olmalı;
 *        son eksik kelime 0xFF ile tamamlanır. Bir kelime iki kez yazılamaz (ECC).
 * @return 0 başarılı, <0 hata
 */
int flash_program(uint32_t addr, const uint8_t *data, size_t len);

#endif /* FLASH_ONCHIP_H */
