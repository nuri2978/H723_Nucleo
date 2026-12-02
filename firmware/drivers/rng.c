/**
 * @file    rng.c
 * @brief   RNG sürücüsü (HSI48 kaynaklı, H72x/73x koşullandırmalı RNG).
 *
 * H723'ün RNG'si CONDRST/CONFIG alanlarına sahip sürümdür; ST HAL ile aynı
 * diziler kullanılır:
 *   Başlatma : RNGEN=0, CONDRST=1 (yapılandırma varsayılanda bırakılır),
 *              CONDRST=0, CONDRST'nin donanımca temizlenmesini bekle, RNGEN=1
 *   Seed hatası (SECS): CONDRST=1 -> 0 ile koşullandırmayı sıfırla, CONDRST
 *              temizlenene kadar bekle, SEIS'i temizle, SECS'in kalkmasını bekle
 *
 * Önceki sürüm (a) başlatmada CR'ye doğrudan yazarak yapılandırmayı bozuyor,
 * (b) seed hatasında yalnızca RNGEN'i kapatıp açıyordu; bu, koşullandırmayı
 * sıfırlamadığı için RNG kalıcı olarak seed hatasında kalıyordu.
 * RNG yine de veri üretemezse sistem kilitlenmez: yedek üreteç kullanılır ve
 * durum loglanır.
 */
#include "drivers/rng.h"

#include <stdbool.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "stm32h7xx_hal.h"

#include "sys/log.h"
#include "util/sha256.h"

#define RNG_SPIN_LIMIT         100000U  /* CONDRST/SECS beklemesi için döngü sınırı */
#define RNG_FALLBACK_AFTER_MS  50U      /* bu süre veri gelmezse yedek üreteç */

static volatile uint32_t s_calls;       /* teşhis: çağrı sayısı */
static volatile uint32_t s_recoveries;  /* teşhis: seed hatası kurtarma sayısı */
static volatile uint32_t s_resets;      /* teşhis: kurtarmanın zaman aşımına uğradığı sayı */
static volatile uint32_t s_fallbacks;   /* teşhis: yedek üreteçle üretilen değer */
static uint32_t          s_last;

/**
 * @brief Bitin temizlenmesini sınırlı sayıda döngüyle bekler.
 * @return Bit temizlendiyse true
 */
static bool wait_clear(volatile uint32_t *reg, uint32_t mask)
{
    for (uint32_t i = 0; i < RNG_SPIN_LIMIT; i++) {
        if ((*reg & mask) == 0U) {
            return true;
        }
    }
    return false;
}

/**
 * @brief Koşullandırma bloğunu sıfırlar (CONDRST 1 -> 0) ve bitmesini bekler.
 *        Yapılandırma alanları (CONFIG1/2/3, CLKDIV, NISTC) korunur.
 */
static bool rng_condition_reset(void)
{
    RNG->CR |= RNG_CR_CONDRST;
    RNG->CR &= ~RNG_CR_CONDRST;
    return wait_clear(&RNG->CR, RNG_CR_CONDRST);
}

/**
 * @brief RNG saatini (HSI48) seçer, koşullandırmayı sıfırlar ve periferi açar.
 */
void rng_init(void)
{
    RCC_PeriphCLKInitTypeDef pclk = {0};

    pclk.PeriphClockSelection = RCC_PERIPHCLK_RNG;
    pclk.RngClockSelection    = RCC_RNGCLKSOURCE_HSI48;
    HAL_RCCEx_PeriphCLKConfig(&pclk);
    __HAL_RCC_RNG_CLK_ENABLE();

    RNG->CR &= ~RNG_CR_RNGEN;
    RNG->CR = (RNG->CR & ~RNG_CR_CED) | RNG_CR_CONDRST;    /* CED=0: saat hatası algılama açık */
    RNG->CR &= ~RNG_CR_CONDRST;
    (void)wait_clear(&RNG->CR, RNG_CR_CONDRST);
    RNG->CR |= RNG_CR_RNGEN;
}

/**
 * @brief Seed ya da saat hatasını ST'nin önerdiği diziyle ele alır.
 *        Kritik bölge içinde çağrılır; bekleme döngüleri sınırlıdır.
 * @param sr RNG_SR'nin okunan değeri
 */
static void rng_handle_error(uint32_t sr)
{
    if ((sr & RNG_SR_CEIS) != 0U) {
        RNG->SR = ~RNG_SR_CEIS;         /* saat hatası: saat düzelince kendiliğinden geçer */
    }
    if ((sr & RNG_SR_SECS) == 0U) {
        if ((sr & RNG_SR_SEIS) != 0U) {
            RNG->SR = ~RNG_SR_SEIS;     /* geçmiş, kendiliğinden düzelmiş hata */
        }
        return;
    }
    s_recoveries++;
    if (!rng_condition_reset()) {
        s_resets++;
        return;
    }
    RNG->SR = ~RNG_SR_SEIS;
    if (!wait_clear(&RNG->SR, RNG_SR_SECS)) {
        s_resets++;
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
