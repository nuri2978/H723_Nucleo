/**
 * @file    rng.c
 * @brief   RNG sürücüsü (HSI48 kaynaklı), RM0468'e uygun hata kurtarmalı.
 *
 * Seed hatası (SECS) kurtarma prosedürü:
 *   1. SEIS bayrağını temizle
 *   2. RNG_DR'den 12 kelime okuyup at (iç boru hattını boşalt)
 *   3. SECS hâlâ set ise RNG'yi BİR KEZ kapatıp aç ve toparlanmasını bekle
 *
 * Önceki sürüm SECS'i görünce RNG'yi sıkı bir döngüde sürekli yeniden
 * başlatıyordu; RNG hiç toparlanamıyor ve çağıran task (tcpip_thread) sonsuza
 * kadar takılıyordu. Artık yeniden başlatmalar arasında bekleme süresi var ve
 * RNG hiçbir şekilde toparlanmazsa sistem kilitlenmez (yedek üretece geçilir,
 * durum loglanır).
 */
#include "drivers/rng.h"

#include <stdbool.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "stm32h7xx_hal.h"

#include "sys/log.h"
#include "util/sha256.h"

#define RNG_FLUSH_WORDS        12U      /* RM0468: seed hatası sonrası atılacak kelime */
#define RNG_RESET_INTERVAL_MS  2U       /* iki tam sıfırlama arasındaki en kısa süre */
#define RNG_FALLBACK_AFTER_MS  50U      /* bu süre veri gelmezse yedek üreteç */

static volatile uint32_t s_calls;       /* teşhis: çağrı sayısı */
static volatile uint32_t s_recoveries;  /* teşhis: seed hatası kurtarma sayısı */
static volatile uint32_t s_resets;      /* teşhis: tam sıfırlama sayısı */
static volatile uint32_t s_fallbacks;   /* teşhis: yedek üreteçle üretilen değer */
static uint32_t          s_last;
static uint32_t          s_last_reset_tick;

/**
 * @brief RNG'yi kapatıp açar (yalnızca kurtarma başarısız olursa çağrılır).
 */
static void rng_reset(void)
{
    RNG->CR &= ~RNG_CR_RNGEN;
    __DSB();
    RNG->SR = ~(RNG_SR_SEIS | RNG_SR_CEIS);
    RNG->CR |= RNG_CR_RNGEN;
    s_last_reset_tick = HAL_GetTick();
    s_resets++;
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
    RNG->CR = RNG_CR_RNGEN;             /* CED=0: saat hatası algılama açık */
    s_last_reset_tick = HAL_GetTick();
}

/**
 * @brief Seed ya da saat hatasını RM0468 prosedürüyle ele alır.
 *        Kritik bölge içinde çağrılır; kısa sürer (en fazla 12 okuma).
 * @param sr RNG_SR'nin okunan değeri
 */
static void rng_handle_error(uint32_t sr)
{
    if ((sr & RNG_SR_CEIS) != 0U) {
        RNG->SR = ~RNG_SR_CEIS;         /* saat hatası: saat düzelince kendiliğinden geçer */
    }
    if ((sr & (RNG_SR_SEIS | RNG_SR_SECS)) == 0U) {
        return;
    }
    RNG->SR = ~RNG_SR_SEIS;
    for (uint32_t i = 0; i < RNG_FLUSH_WORDS; i++) {
        (void)RNG->DR;
    }
    s_recoveries++;
    if ((RNG->SR & RNG_SR_SECS) != 0U &&
        (HAL_GetTick() - s_last_reset_tick) >= RNG_RESET_INTERVAL_MS) {
        rng_reset();
    }
}

/**
 * @brief RNG kullanılamadığında son çare: DWT sayacı, tick, sayaç ve son
 *        değerin SHA-256 özeti. Kriptografik kalitede değildir; yalnızca sistemin
 *        kilitlenmemesi içindir ve kullanımı s_fallbacks ile izlenir.
 */
static uint32_t rng_fallback(void)
{
    uint32_t seed[4] = { DWT->CYCCNT, HAL_GetTick(), s_calls, s_last };
    uint8_t digest[SHA256_DIGEST_SIZE];
    uint32_t v;

    sha256(seed, sizeof seed, digest);
    memcpy(&v, digest, sizeof v);
    if (s_fallbacks++ == 0U) {
        log_printf("UYARI: RNG %u ms veri üretmedi (SR %02lX), yedek üreteç kullanılıyor",
                   (unsigned)RNG_FALLBACK_AFTER_MS, (unsigned long)RNG->SR);
    }
    return v;
}

/**
 * @brief Bir sonraki 32 bitlik rastgele değeri döndürür.
 *        Kritik bölge yalnızca register erişimlerini kapsar; veri hazır değilse
 *        kesmeler açıkken tekrar denenir. Sıfır ve ardışık aynı değer reddedilir.
 */
uint32_t rng_u32(void)
{
    const uint32_t start = HAL_GetTick();

    s_calls++;
    for (uint32_t spins = 0;; spins++) {
        uint32_t value = 0;
        bool ok = false;

        taskENTER_CRITICAL();
        const uint32_t sr = RNG->SR;
        if ((sr & (RNG_SR_SECS | RNG_SR_SEIS | RNG_SR_CEIS)) != 0U) {
            rng_handle_error(sr);
        } else if ((sr & RNG_SR_DRDY) != 0U) {
            value = RNG->DR;
            if (value != 0U && value != s_last) {
                s_last = value;
                ok = true;
            }
        }
        taskEXIT_CRITICAL();

        if (ok) {
            return value;
        }
        if ((HAL_GetTick() - start) >= RNG_FALLBACK_AFTER_MS) {
            return rng_fallback();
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
void rng_stats(rng_stats_t *st)
{
    st->calls      = s_calls;
    st->recoveries = s_recoveries;
    st->resets     = s_resets;
    st->fallbacks  = s_fallbacks;
    st->sr         = RNG->SR;
}
