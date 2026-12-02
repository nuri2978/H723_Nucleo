/**
 * @file    rng.c
 * @brief   RNG sürücüsü. Seed/clock hatasında periferi yeniden başlatır.
 */
#include "drivers/rng.h"

#include <stdbool.h>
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

static volatile uint32_t s_calls;      /* teşhis: çağrı sayısı */
static volatile uint32_t s_restarts;   /* teşhis: hata sonrası yeniden başlatma */

/**
 * @brief Bir sonraki 32 bitlik rastgele değeri okur.
 *        Kritik bölge yalnızca tek bir register okumasını kapsar; veri hazır
 *        değilse kesmeler açıkken tekrar denenir (sistem asla RNG'de donmaz).
 *        Sıfır ve ardışık aynı değer (takılı kalma) kabul edilmez.
 */
uint32_t rng_u32(void)
{
    static uint32_t last;

    s_calls++;
    for (uint32_t spins = 0;; spins++) {
        uint32_t value = 0;
        bool ok = false;

        taskENTER_CRITICAL();
        const uint32_t sr = RNG->SR;
        if ((sr & (RNG_SR_SECS | RNG_SR_CECS)) != 0U) {
            s_restarts++;
            rng_restart();
        } else if ((sr & RNG_SR_DRDY) != 0U) {
            value = RNG->DR;
            if (value != 0U && value != last) {
                last = value;
                ok = true;
            }
        }
        taskEXIT_CRITICAL();

        if (ok) {
            return value;
        }
        if (spins > 64U && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
            taskYIELD();
        }
    }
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

/**
 * @brief Teşhis sayaçlarını döndürür.
 */
void rng_stats(uint32_t *calls, uint32_t *restarts, uint32_t *sr)
{
    *calls = s_calls;
    *restarts = s_restarts;
    *sr = RNG->SR;
}
