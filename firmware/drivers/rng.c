/**
 * @file    rng.c
 * @brief   RNG sürücüsü. Seed/clock hatasında periferi yeniden başlatır.
 */
#include "drivers/rng.h"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "stm32h7xx_hal.h"

/**
 * @brief RNG'yi sıfırlayıp yeniden etkinleştirir (SECS/CECS hatası sonrası).
 */
static void rng_restart(void)
{
    RNG->CR &= ~RNG_CR_RNGEN;
    RNG->SR = 0;
    RNG->CR |= RNG_CR_RNGEN;
}

/**
 * @brief RNG saatini (HSI48) seçer ve periferi açar.
 */
void rng_init(void)
{
    RCC_PeriphCLKInitTypeDef pclk = {0};

    pclk.PeriphClockSelection = RCC_PERIPHCLK_RNG;
    pclk.RngClockSelection    = RCC_RNGCLKSOURCE_HSI48;
    HAL_RCCEx_PeriphCLKConfig(&pclk);
    __HAL_RCC_RNG_CLK_ENABLE();
    rng_restart();
}

/**
 * @brief Bir sonraki 32 bitlik rastgele değeri bekleyerek okur.
 *        Ardışık iki aynı değer (takılı kalma) ve hata bayrakları kontrol edilir.
 */
uint32_t rng_u32(void)
{
    static uint32_t last;
    uint32_t value;

    taskENTER_CRITICAL();
    for (;;) {
        if ((RNG->SR & (RNG_SR_SECS | RNG_SR_CECS)) != 0U) {
            rng_restart();
        }
        if ((RNG->SR & RNG_SR_DRDY) == 0U) {
            continue;
        }
        value = RNG->DR;
        if (value != 0U && value != last) {
            break;
        }
    }
    last = value;
    taskEXIT_CRITICAL();
    return value;
}

/**
 * @brief Buffer'ı 4'er baytlık rastgele bloklarla doldurur.
 */
void rng_fill(void *buf, size_t len)
{
    uint8_t *p = buf;

    while (len > 0U) {
        uint32_t r = rng_u32();
        size_t n = len < sizeof r ? len : sizeof r;
        memcpy(p, &r, n);
        p += n;
        len -= n;
    }
}
