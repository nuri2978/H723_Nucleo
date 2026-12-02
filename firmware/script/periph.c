/**
 * @file    periph.c
 * @brief   Script çevre birimleri: ADC, DAC, PWM (timer), I2C, SPI, UART.
 *
 * Yalnızca ScriptTask'tan çağrılır (aynı anda tek script), bu yüzden durum
 * değişkenleri kilitsizdir; UART alım halkası kesmeyle doldurulur.
 *
 * Saat kaynakları:
 *   I2C1/2/3/5 ve I2C4: HSI 64 MHz (TIMINGR değerleri bu saate göre sabit)
 *   SPI1-6: varsayılan çekirdek saatleri; frekans HAL'den sorgulanır
 *   USART/UART: varsayılan (PCLK1/PCLK2), HAL baud'u kendisi hesaplar
 *   Timer'lar: APB timer saati (APB bölücü != 1 ise PCLK x 2)
 */
#include "script/periph.h"

#include <string.h>

#include "stm32h7xx_hal.h"

#include "drivers/adc_sensors.h"
#include "gpio/pin_manager.h"
#include "script/pinmap.h"
#include "sys/monitor.h"

#define I2C_COUNT          6        /* indeks 1..5 */
#define SPI_COUNT          7        /* indeks 1..6 */
#define UART_COUNT         11       /* indeks 1..10 (3 = konsol, kullanılmaz) */
#define TIM_COUNT          25       /* indeks 1..24 */
#define UART_RING_SLOTS    3        /* aynı anda açık UART sayısı */
#define UART_RING_SIZE     512U
#define UART_IRQ_PRIO      6
#define PWM_MAX            16
#define I2C_TIMEOUT_MS     50U
#define SPI_TIMEOUT_MS     100U

/* HSI 64 MHz için I2C TIMINGR (ST AN4235 tablolarının 64 MHz karşılığı) */
#define I2C_TIMING_100K    0xF0420F13UL     /* PRESC 15, SCLDEL 4, SDADEL 2, SCLH 15, SCLL 19 */
#define I2C_TIMING_400K    0x70320309UL     /* PRESC 7,  SCLDEL 3, SDADEL 2, SCLH 3,  SCLL 9  */

/* ======================================================================== */
/*  Ortak yardımcılar                                                         */
/* ======================================================================== */

/** @brief Hata açıklaması. */
const char *periph_err_str(periph_err_t e)
{
    switch (e) {
    case PERIPH_OK:           return "tamam";
    case PERIPH_ERR_LOCKED:   return "pin kilitli (config/script_pins.h)";
    case PERIPH_ERR_BUSY:     return "pin ya da çevre birimi kullanımda";
    case PERIPH_ERR_NOFUNC:   return "bu pinde istenen fonksiyon yok";
    case PERIPH_ERR_MISMATCH: return "pinler aynı çevre birimine bağlanamıyor";
    case PERIPH_ERR_ARG:      return "geçersiz argüman";
    case PERIPH_ERR_NACK:     return "cihaz cevap vermedi (NACK)";
    case PERIPH_ERR_TIMEOUT:  return "zaman aşımı";
    case PERIPH_ERR_CLOSED:   return "veri yolu kapalı";
    default:                  return "donanım hatası";
    }
}

/** @brief Pin referansı verilmiş mi? */
static bool present(pin_ref_t p)
{
    return p.port != PERIPH_PIN_NONE;
}

/** @brief Pini script adına sahiplenir (kilit ve sahiplik kontrolüyle). */
static periph_err_t claim(pin_ref_t p)
{
    if (!pm_is_allowed(p.port, p.pin)) {
        return PERIPH_ERR_LOCKED;
    }
    switch (pm_claim(p.port, p.pin, OWNER_SCRIPT)) {
    case PM_OK:       return PERIPH_OK;
    case PM_ERR_BUSY: return PERIPH_ERR_BUSY;
    default:          return PERIPH_ERR_ARG;
    }
}

/** @brief Pini bırakır (eski yapılandırması geri yüklenir). */
static void unclaim(pin_ref_t p)
{
    if (present(p)) {
        (void)pm_release(p.port, p.pin, OWNER_SCRIPT);
    }
}

/**
 * @brief Pin listesini sırayla sahiplenir; biri başarısız olursa alınanları bırakır.
 */
static periph_err_t claim_all(const pin_ref_t *pins, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (!present(pins[i])) {
            continue;
        }
        periph_err_t e = claim(pins[i]);
        if (e != PERIPH_OK) {
            while (i-- > 0U) {
                unclaim(pins[i]);
            }
            return e;
        }
    }
    return PERIPH_OK;
}

/** @brief Pini alternatif fonksiyon olarak kurar. */
static void set_af(pin_ref_t p, uint8_t af, bool open_drain, uint32_t pull)
{
    if (present(p)) {
        (void)pm_configure(p.port, p.pin, OWNER_SCRIPT, open_drain ? GPIO_MODE_AF_OD : GPIO_MODE_AF_PP,
                           pull, GPIO_SPEED_FREQ_VERY_HIGH, af);
    }
}

/** @brief Pini analog kurar (ADC/DAC). */
static void set_analog(pin_ref_t p)
{
    (void)pm_configure(p.port, p.pin, OWNER_SCRIPT, GPIO_MODE_ANALOG, GPIO_NOPULL, GPIO_SPEED_FREQ_LOW, 0);
}

/** @brief Verilen pin, pinmap'te bu fonksiyon için herhangi bir örneğe sahip mi? */
static bool has_func(pin_ref_t p, pin_func_t f)
{
    return present(p) && pinmap_find(p.port, p.pin, f, 0) != NULL;
}

/* ======================================================================== */
/*  ADC                                                                       */
/* ======================================================================== */

static const uint32_t k_adc_channels[20] = {
    ADC_CHANNEL_0,  ADC_CHANNEL_1,  ADC_CHANNEL_2,  ADC_CHANNEL_3,  ADC_CHANNEL_4,
    ADC_CHANNEL_5,  ADC_CHANNEL_6,  ADC_CHANNEL_7,  ADC_CHANNEL_8,  ADC_CHANNEL_9,
    ADC_CHANNEL_10, ADC_CHANNEL_11, ADC_CHANNEL_12, ADC_CHANNEL_13, ADC_CHANNEL_14,
    ADC_CHANNEL_15, ADC_CHANNEL_16, ADC_CHANNEL_17, ADC_CHANNEL_18, ADC_CHANNEL_19,
};

static ADC_HandleTypeDef s_adc[3];      /* [1] = ADC1, [2] = ADC2 */
static bool              s_adc_ready[3];

/** @brief ADC1/ADC2'yi 12 bit, tek dönüşüm modunda başlatır ve kalibre eder. */
static bool adc12_init(uint8_t n)
{
    ADC_HandleTypeDef *h = &s_adc[n];

    if (s_adc_ready[n]) {
        return true;
    }
    __HAL_RCC_ADC12_CLK_ENABLE();
    memset(h, 0, sizeof *h);
    h->Instance                      = (n == 1U) ? ADC1 : ADC2;
    h->Init.ClockPrescaler           = ADC_CLOCK_ASYNC_DIV4;        /* per_ck 64 MHz / 4 */
    h->Init.Resolution               = ADC_RESOLUTION_12B;
    h->Init.ScanConvMode             = ADC_SCAN_DISABLE;
    h->Init.EOCSelection             = ADC_EOC_SINGLE_CONV;
    h->Init.LowPowerAutoWait         = DISABLE;
    h->Init.ContinuousConvMode       = DISABLE;
    h->Init.NbrOfConversion          = 1;
    h->Init.DiscontinuousConvMode    = DISABLE;
    h->Init.ExternalTrigConv         = ADC_SOFTWARE_START;
    h->Init.ExternalTrigConvEdge     = ADC_EXTERNALTRIGCONVEDGE_NONE;
    h->Init.ConversionDataManagement = ADC_CONVERSIONDATA_DR;
    h->Init.Overrun                  = ADC_OVR_DATA_OVERWRITTEN;
    h->Init.LeftBitShift             = ADC_LEFTBITSHIFT_NONE;
    h->Init.OversamplingMode         = DISABLE;
    if (HAL_ADC_Init(h) != HAL_OK ||
        HAL_ADCEx_Calibration_Start(h, ADC_CALIB_OFFSET_LINEARITY, ADC_SINGLE_ENDED) != HAL_OK) {
        return false;
    }
    s_adc_ready[n] = true;
    return true;
}

/** @brief ADC1/ADC2 kanalını tek dönüşümle okur. */
static bool adc12_read(uint8_t n, uint8_t ch, uint16_t *raw)
{
    ADC_ChannelConfTypeDef c = {0};
    ADC_HandleTypeDef *h = &s_adc[n];
    bool ok;

    c.Channel      = k_adc_channels[ch];
    c.Rank         = ADC_REGULAR_RANK_1;
    c.SamplingTime = ADC_SAMPLETIME_64CYCLES_5;
    c.SingleDiff   = ADC_SINGLE_ENDED;
    c.OffsetNumber = ADC_OFFSET_NONE;
    if (HAL_ADC_ConfigChannel(h, &c) != HAL_OK || HAL_ADC_Start(h) != HAL_OK) {
        return false;
    }
    ok = HAL_ADC_PollForConversion(h, 10U) == HAL_OK;
    if (ok) {
        *raw = (uint16_t)HAL_ADC_GetValue(h);
    }
    HAL_ADC_Stop(h);
    return ok;
}

/** @brief Pin ADC değerini okur. */
periph_err_t periph_adc_read(pin_ref_t p, uint16_t *raw12)
{
    const pinmap_entry_t *e = NULL;
    periph_err_t err;

    for (uint8_t n = 1; n <= 3U && e == NULL; n++) {
        e = pinmap_find(p.port, p.pin, PF_ADC, n);
    }
    if (e == NULL || e->ch >= 20U) {
        return PERIPH_ERR_NOFUNC;
    }
    err = claim(p);
    if (err != PERIPH_OK) {
        return err;
    }
    set_analog(p);

    if (e->inst == 3U) {
        uint32_t v;
        if (!adc_sensors_read_channel(k_adc_channels[e->ch], &v)) {
            return PERIPH_ERR_HW;
        }
        *raw12 = (uint16_t)v;
        return PERIPH_OK;
    }
    if (!adc12_init(e->inst) || !adc12_read(e->inst, e->ch, raw12)) {
        return PERIPH_ERR_HW;
    }
    return PERIPH_OK;
}

/** @brief Monitor'ün ölçtüğü VDDA; henüz ölçüm yoksa 3300 mV. */
uint32_t periph_vdda_mv(void)
{
    monitor_sys_t s;

    monitor_get_sys(&s);
    return (s.vdda_mv > 1000U) ? s.vdda_mv : 3300U;
}

/* ======================================================================== */
/*  DAC                                                                       */
/* ======================================================================== */

static uint8_t s_dac_enabled;           /* bit0 = OUT1, bit1 = OUT2 */

/** @brief DAC çıkışını yazar (12 bit, sağa hizalı). */
periph_err_t periph_dac_write(pin_ref_t p, uint16_t value12)
{
    const pinmap_entry_t *e = pinmap_find(p.port, p.pin, PF_DAC, 1);
    periph_err_t err;

    if (e == NULL) {
        return PERIPH_ERR_NOFUNC;
    }
    if (value12 > 4095U) {
        value12 = 4095U;
    }
    if ((s_dac_enabled & (1U << (e->ch - 1U))) == 0U) {
        err = claim(p);
        if (err != PERIPH_OK) {
            return err;
        }
        set_analog(p);
        __HAL_RCC_DAC12_CLK_ENABLE();
        DAC1->CR |= (e->ch == 1U) ? DAC_CR_EN1 : DAC_CR_EN2;
        s_dac_enabled |= (uint8_t)(1U << (e->ch - 1U));
    }
    if (e->ch == 1U) {
        DAC1->DHR12R1 = value12;
    } else {
        DAC1->DHR12R2 = value12;
    }
    return PERIPH_OK;
}

/** @brief DAC çıkışlarını kapatır. */
static void dac_release(void)
{
    if (s_dac_enabled != 0U) {
        DAC1->CR &= ~(DAC_CR_EN1 | DAC_CR_EN2);
        s_dac_enabled = 0;
    }
}

/* ======================================================================== */
/*  PWM                                                                       */
/* ======================================================================== */

/** @brief Timer bilgisi. */
typedef struct {
    TIM_TypeDef *tim;
    uint8_t      apb;       /* 1 / 2 */
    bool         adv;       /* BDTR.MOE gerekli (TIM1/8/15/16/17) */
} tim_info_t;

/** @brief Timer çalışma durumu. */
typedef struct {
    uint32_t freq;
    uint8_t  ch_mask;
} tim_state_t;

/** @brief Aktif PWM pini. */
typedef struct {
    bool      used;
    pin_ref_t pin;
    uint8_t   tim;
    uint8_t   ch;
} pwm_pin_t;

static const tim_info_t k_tims[TIM_COUNT] = {
    [1]  = { TIM1,  2, true },  [2]  = { TIM2,  1, false }, [3]  = { TIM3,  1, false },
    [4]  = { TIM4,  1, false }, [5]  = { TIM5,  1, false }, [8]  = { TIM8,  2, true },
    [12] = { TIM12, 1, false }, [13] = { TIM13, 1, false }, [14] = { TIM14, 1, false },
    [15] = { TIM15, 2, true },  [16] = { TIM16, 2, true },  [17] = { TIM17, 2, true },
    [23] = { TIM23, 1, false }, [24] = { TIM24, 1, false },
};

static tim_state_t s_tim[TIM_COUNT];
static pwm_pin_t   s_pwm[PWM_MAX];

/** @brief Timer çevre birimi saatini açar. */
static void tim_clock_enable(uint8_t n)
{
    switch (n) {
    case 1:  __HAL_RCC_TIM1_CLK_ENABLE();  break;
    case 2:  __HAL_RCC_TIM2_CLK_ENABLE();  break;
    case 3:  __HAL_RCC_TIM3_CLK_ENABLE();  break;
    case 4:  __HAL_RCC_TIM4_CLK_ENABLE();  break;
    case 5:  __HAL_RCC_TIM5_CLK_ENABLE();  break;
    case 8:  __HAL_RCC_TIM8_CLK_ENABLE();  break;
    case 12: __HAL_RCC_TIM12_CLK_ENABLE(); break;
    case 13: __HAL_RCC_TIM13_CLK_ENABLE(); break;
    case 14: __HAL_RCC_TIM14_CLK_ENABLE(); break;
    case 15: __HAL_RCC_TIM15_CLK_ENABLE(); break;
    case 16: __HAL_RCC_TIM16_CLK_ENABLE(); break;
    case 17: __HAL_RCC_TIM17_CLK_ENABLE(); break;
    case 23: __HAL_RCC_TIM23_CLK_ENABLE(); break;
    case 24: __HAL_RCC_TIM24_CLK_ENABLE(); break;
    default: break;
    }
}

/** @brief Timer giriş saati (APB bölücü 1 değilse PCLK x 2). */
static uint32_t tim_clock(uint8_t apb)
{
    if (apb == 1U) {
        const uint32_t pclk = HAL_RCC_GetPCLK1Freq();
        return ((RCC->D2CFGR & RCC_D2CFGR_D2PPRE1) == 0U) ? pclk : 2U * pclk;
    }
    const uint32_t pclk = HAL_RCC_GetPCLK2Freq();
    return ((RCC->D2CFGR & RCC_D2CFGR_D2PPRE2) == 0U) ? pclk : 2U * pclk;
}

/** @brief Kanalın CCR register'ı. */
static volatile uint32_t *tim_ccr(TIM_TypeDef *t, uint8_t ch)
{
    return &t->CCR1 + (ch - 1U);
}

/** @brief Doluluk oranını CCR'ye yazar. */
static void tim_set_duty(uint8_t n, uint8_t ch, uint32_t duty_x10)
{
    TIM_TypeDef *t = k_tims[n].tim;

    *tim_ccr(t, ch) = (uint32_t)(((uint64_t)(t->ARR + 1U) * duty_x10) / 1000U);
}

/** @brief Timer'ı verilen frekansa kurar ve çalıştırır. */
static periph_err_t tim_setup(uint8_t n, uint32_t freq)
{
    TIM_TypeDef *t = k_tims[n].tim;
    const uint32_t clk = tim_clock(k_tims[n].apb);
    const uint32_t total = clk / freq;
    uint32_t psc, arr;

    if (total < 2U) {
        return PERIPH_ERR_ARG;
    }
    psc = (total - 1U) / 65536U;
    arr = total / (psc + 1U) - 1U;
    if (psc > 0xFFFFU || arr < 1U) {
        return PERIPH_ERR_ARG;
    }
    tim_clock_enable(n);
    t->CR1 = 0;
    t->PSC = psc;
    t->ARR = arr;
    t->CR1 = TIM_CR1_ARPE;
    t->EGR = TIM_EGR_UG;
    if (k_tims[n].adv) {
        t->BDTR |= TIM_BDTR_MOE;
    }
    t->CR1 |= TIM_CR1_CEN;
    s_tim[n].freq = freq;
    return PERIPH_OK;
}

/** @brief Kanalı PWM mod 1 (önyüklemeli) olarak açar. */
static void tim_channel_on(uint8_t n, uint8_t ch)
{
    TIM_TypeDef *t = k_tims[n].tim;
    volatile uint32_t *ccmr = (ch <= 2U) ? &t->CCMR1 : &t->CCMR2;
    const uint32_t shift = ((ch - 1U) & 1U) ? 8U : 0U;

    *ccmr = (*ccmr & ~(0x10073UL << shift)) | ((6UL << 4) | TIM_CCMR1_OC1PE) << shift;
    t->CCER |= TIM_CCER_CC1E << ((ch - 1U) * 4U);
    t->EGR = TIM_EGR_UG;
}

/** @brief Pinin aktif PWM kaydı. */
static pwm_pin_t *pwm_find(pin_ref_t p)
{
    for (int i = 0; i < PWM_MAX; i++) {
        if (s_pwm[i].used && s_pwm[i].pin.port == p.port && s_pwm[i].pin.pin == p.pin) {
            return &s_pwm[i];
        }
    }
    return NULL;
}

/** @brief PWM başlat / frekans ve doluluk güncelle. */
periph_err_t periph_pwm_start(pin_ref_t p, uint32_t freq_hz, uint32_t duty_x10, uint8_t *timer)
{
    pwm_pin_t *pw = pwm_find(p);
    const pinmap_entry_t *e = NULL;
    periph_err_t err;

    if (freq_hz < 1U || freq_hz > 10000000U || duty_x10 > 1000U) {
        return PERIPH_ERR_ARG;
    }
    if (pw != NULL) {                               /* zaten çalışıyor: güncelle */
        tim_state_t *ts = &s_tim[pw->tim];
        if (ts->freq != freq_hz) {
            if (ts->ch_mask != (1U << (pw->ch - 1U))) {
                return PERIPH_ERR_BUSY;             /* timer başka kanalda farklı frekansta */
            }
            err = tim_setup(pw->tim, freq_hz);
            if (err != PERIPH_OK) {
                return err;
            }
        }
        tim_set_duty(pw->tim, pw->ch, duty_x10);
        if (timer != NULL) {
            *timer = pw->tim;
        }
        return PERIPH_OK;
    }

    /* Uygun timer: boşta olan ya da aynı frekansta çalışan */
    for (uint8_t n = 1; n < TIM_COUNT; n++) {
        const pinmap_entry_t *c = pinmap_find(p.port, p.pin, PF_PWM, n);
        if (c == NULL || k_tims[n].tim == NULL) {
            continue;
        }
        if ((s_tim[n].ch_mask & (1U << (c->ch - 1U))) != 0U) {
            continue;                               /* kanal başka pinde */
        }
        if (s_tim[n].ch_mask == 0U || s_tim[n].freq == freq_hz) {
            e = c;
            break;
        }
    }
    if (e == NULL) {
        return has_func(p, PF_PWM) ? PERIPH_ERR_BUSY : PERIPH_ERR_NOFUNC;
    }
    pw = NULL;
    for (int i = 0; i < PWM_MAX && pw == NULL; i++) {
        pw = s_pwm[i].used ? NULL : &s_pwm[i];
    }
    if (pw == NULL) {
        return PERIPH_ERR_BUSY;
    }
    err = claim(p);
    if (err != PERIPH_OK) {
        return err;
    }
    if (s_tim[e->inst].ch_mask == 0U) {
        err = tim_setup(e->inst, freq_hz);
        if (err != PERIPH_OK) {
            unclaim(p);
            return err;
        }
    }
    set_af(p, e->af, false, GPIO_NOPULL);
    tim_set_duty(e->inst, e->ch, duty_x10);
    tim_channel_on(e->inst, e->ch);
    s_tim[e->inst].ch_mask |= (uint8_t)(1U << (e->ch - 1U));
    *pw = (pwm_pin_t){ true, p, e->inst, e->ch };
    if (timer != NULL) {
        *timer = e->inst;
    }
    return PERIPH_OK;
}

/** @brief Doluluk oranını günceller. */
periph_err_t periph_pwm_duty(pin_ref_t p, uint32_t duty_x10)
{
    pwm_pin_t *pw = pwm_find(p);

    if (pw == NULL) {
        return PERIPH_ERR_CLOSED;
    }
    if (duty_x10 > 1000U) {
        return PERIPH_ERR_ARG;
    }
    tim_set_duty(pw->tim, pw->ch, duty_x10);
    return PERIPH_OK;
}

/** @brief Kanalı kapatır; timer'da başka kanal kalmadıysa timer'ı durdurur. */
static void pwm_off(pwm_pin_t *pw)
{
    TIM_TypeDef *t = k_tims[pw->tim].tim;
    tim_state_t *ts = &s_tim[pw->tim];

    t->CCER &= ~(TIM_CCER_CC1E << ((pw->ch - 1U) * 4U));
    *tim_ccr(t, pw->ch) = 0;
    ts->ch_mask &= (uint8_t)~(1U << (pw->ch - 1U));
    if (ts->ch_mask == 0U) {
        t->CR1 = 0;
        ts->freq = 0;
    }
    unclaim(pw->pin);
    pw->used = false;
}

/** @brief PWM'i durdurur. */
periph_err_t periph_pwm_stop(pin_ref_t p)
{
    pwm_pin_t *pw = pwm_find(p);

    if (pw == NULL) {
        return PERIPH_ERR_CLOSED;
    }
    pwm_off(pw);
    return PERIPH_OK;
}

/* ======================================================================== */
/*  I2C                                                                       */
/* ======================================================================== */

/** @brief Açık I2C veri yolu. */
typedef struct {
    I2C_HandleTypeDef h;
    bool              open;
    pin_ref_t         scl, sda;
} i2c_slot_t;

static I2C_TypeDef *const k_i2c[I2C_COUNT] = { NULL, I2C1, I2C2, I2C3, I2C4, I2C5 };
static i2c_slot_t  s_i2c[I2C_COUNT];
static bool        s_i2c_clk_set;

/** @brief I2C çekirdek saatlerini HSI 64 MHz'e alır (bir kez). */
static void i2c_kernel_clock(void)
{
    RCC_PeriphCLKInitTypeDef c = {0};

    if (s_i2c_clk_set) {
        return;
    }
    c.PeriphClockSelection = RCC_PERIPHCLK_I2C123 | RCC_PERIPHCLK_I2C4;
    c.I2c123ClockSelection = RCC_I2C123CLKSOURCE_HSI;
    c.I2c4ClockSelection   = RCC_I2C4CLKSOURCE_HSI;
    (void)HAL_RCCEx_PeriphCLKConfig(&c);
    s_i2c_clk_set = true;
}

/** @brief I2C çevre birimi saatini açar. */
static void i2c_clock_enable(uint8_t n)
{
    switch (n) {
    case 1:  __HAL_RCC_I2C1_CLK_ENABLE(); break;
    case 2:  __HAL_RCC_I2C2_CLK_ENABLE(); break;
    case 3:  __HAL_RCC_I2C3_CLK_ENABLE(); break;
    case 4:  __HAL_RCC_I2C4_CLK_ENABLE(); break;
    case 5:  __HAL_RCC_I2C5_CLK_ENABLE(); break;
    default: break;
    }
}

/** @brief HAL sonucunu periph hatasına çevirir. */
static periph_err_t i2c_result(i2c_slot_t *s, HAL_StatusTypeDef st)
{
    if (st == HAL_OK) {
        return PERIPH_OK;
    }
    if ((HAL_I2C_GetError(&s->h) & HAL_I2C_ERROR_AF) != 0U) {
        return PERIPH_ERR_NACK;
    }
    return (st == HAL_TIMEOUT) ? PERIPH_ERR_TIMEOUT : PERIPH_ERR_HW;
}

/** @brief Açık I2C yuvası ya da NULL. */
static i2c_slot_t *i2c_get(uint8_t inst)
{
    return (inst < I2C_COUNT && s_i2c[inst].open) ? &s_i2c[inst] : NULL;
}

/** @brief I2C master açar. */
periph_err_t periph_i2c_open(pin_ref_t scl, pin_ref_t sda, uint32_t khz, uint8_t *inst, uint32_t *actual_khz)
{
    const pinmap_entry_t *es = NULL, *ed = NULL;
    bool pair_busy = false;
    uint8_t n;
    periph_err_t err;

    if (!has_func(scl, PF_I2C_SCL) || !has_func(sda, PF_I2C_SDA)) {
        return PERIPH_ERR_NOFUNC;
    }
    for (n = 1; n < I2C_COUNT; n++) {
        es = pinmap_find(scl.port, scl.pin, PF_I2C_SCL, n);
        ed = pinmap_find(sda.port, sda.pin, PF_I2C_SDA, n);
        if (es != NULL && ed != NULL) {
            if (!s_i2c[n].open) {
                break;
            }
            pair_busy = true;
        }
    }
    if (n >= I2C_COUNT) {
        return pair_busy ? PERIPH_ERR_BUSY : PERIPH_ERR_MISMATCH;
    }
    const pin_ref_t pins[2] = { scl, sda };
    err = claim_all(pins, 2);
    if (err != PERIPH_OK) {
        return err;
    }
    set_af(scl, es->af, true, GPIO_PULLUP);         /* dahili pull-up: kısa hatlarda yeterli */
    set_af(sda, ed->af, true, GPIO_PULLUP);

    i2c_kernel_clock();
    i2c_clock_enable(n);
    i2c_slot_t *s = &s_i2c[n];
    memset(&s->h, 0, sizeof s->h);
    s->h.Instance              = k_i2c[n];
    s->h.Init.Timing           = (khz > 100U) ? I2C_TIMING_400K : I2C_TIMING_100K;
    s->h.Init.AddressingMode   = I2C_ADDRESSINGMODE_7BIT;
    s->h.Init.DualAddressMode  = I2C_DUALADDRESS_DISABLE;
    s->h.Init.OwnAddress2Masks = I2C_OA2_NOMASK;
    s->h.Init.GeneralCallMode  = I2C_GENERALCALL_DISABLE;
    s->h.Init.NoStretchMode    = I2C_NOSTRETCH_DISABLE;
    if (HAL_I2C_Init(&s->h) != HAL_OK) {
        unclaim(scl);
        unclaim(sda);
        return PERIPH_ERR_HW;
    }
    (void)HAL_I2CEx_ConfigAnalogFilter(&s->h, I2C_ANALOGFILTER_ENABLE);
    s->open = true;
    s->scl  = scl;
    s->sda  = sda;
    *inst = n;
    *actual_khz = (khz > 100U) ? 400U : 100U;
    return PERIPH_OK;
}

/** @brief Cihaza veri yazar. */
periph_err_t periph_i2c_write(uint8_t inst, uint8_t addr, const uint8_t *d, size_t n)
{
    i2c_slot_t *s = i2c_get(inst);

    if (s == NULL) {
        return PERIPH_ERR_CLOSED;
    }
    return i2c_result(s, HAL_I2C_Master_Transmit(&s->h, (uint16_t)(addr << 1), (uint8_t *)d,
                                                 (uint16_t)n, I2C_TIMEOUT_MS + n));
}

/** @brief Cihazdan veri okur. */
periph_err_t periph_i2c_read(uint8_t inst, uint8_t addr, uint8_t *d, size_t n)
{
    i2c_slot_t *s = i2c_get(inst);

    if (s == NULL) {
        return PERIPH_ERR_CLOSED;
    }
    return i2c_result(s, HAL_I2C_Master_Receive(&s->h, (uint16_t)(addr << 1), d, (uint16_t)n,
                                                I2C_TIMEOUT_MS + n));
}

/** @brief 8 bitlik register'dan okur. */
periph_err_t periph_i2c_read_reg(uint8_t inst, uint8_t addr, uint8_t reg, uint8_t *d, size_t n)
{
    i2c_slot_t *s = i2c_get(inst);

    if (s == NULL) {
        return PERIPH_ERR_CLOSED;
    }
    return i2c_result(s, HAL_I2C_Mem_Read(&s->h, (uint16_t)(addr << 1), reg, I2C_MEMADD_SIZE_8BIT,
                                          d, (uint16_t)n, I2C_TIMEOUT_MS + n));
}

/** @brief 8 bitlik register'a yazar. */
periph_err_t periph_i2c_write_reg(uint8_t inst, uint8_t addr, uint8_t reg, const uint8_t *d, size_t n)
{
    i2c_slot_t *s = i2c_get(inst);

    if (s == NULL) {
        return PERIPH_ERR_CLOSED;
    }
    return i2c_result(s, HAL_I2C_Mem_Write(&s->h, (uint16_t)(addr << 1), reg, I2C_MEMADD_SIZE_8BIT,
                                           (uint8_t *)d, (uint16_t)n, I2C_TIMEOUT_MS + n));
}

/** @brief Adreste cihaz var mı (tek deneme)? */
bool periph_i2c_probe(uint8_t inst, uint8_t addr)
{
    i2c_slot_t *s = i2c_get(inst);

    return s != NULL && HAL_I2C_IsDeviceReady(&s->h, (uint16_t)(addr << 1), 1, 5U) == HAL_OK;
}

/** @brief I2C'yi kapatır, pinleri bırakır. */
void periph_i2c_close(uint8_t inst)
{
    i2c_slot_t *s = i2c_get(inst);

    if (s == NULL) {
        return;
    }
    (void)HAL_I2C_DeInit(&s->h);
    unclaim(s->scl);
    unclaim(s->sda);
    s->open = false;
}

/* ======================================================================== */
/*  SPI                                                                       */
/* ======================================================================== */

/** @brief Açık SPI veri yolu. */
typedef struct {
    SPI_HandleTypeDef h;
    bool              open;
    pin_ref_t         sck, miso, mosi;
} spi_slot_t;

static SPI_TypeDef *const k_spi[SPI_COUNT] = { NULL, SPI1, SPI2, SPI3, SPI4, SPI5, SPI6 };
static spi_slot_t s_spi[SPI_COUNT];

/** @brief SPI saatini açar ve çekirdek saat frekansını döndürür. */
static uint32_t spi_clock_enable(uint8_t n)
{
    switch (n) {
    case 1:  __HAL_RCC_SPI1_CLK_ENABLE(); return HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_SPI123);
    case 2:  __HAL_RCC_SPI2_CLK_ENABLE(); return HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_SPI123);
    case 3:  __HAL_RCC_SPI3_CLK_ENABLE(); return HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_SPI123);
    case 4:  __HAL_RCC_SPI4_CLK_ENABLE(); return HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_SPI45);
    case 5:  __HAL_RCC_SPI5_CLK_ENABLE(); return HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_SPI45);
    case 6:  __HAL_RCC_SPI6_CLK_ENABLE(); return HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_SPI6);
    default: return 0;
    }
}

/** @brief İstenen hızı geçmeyen en küçük bölücüyü seçer (2..256). */
static uint32_t spi_prescaler(uint32_t kernel, uint32_t hz, uint32_t *actual)
{
    static const uint32_t presc[8] = {
        SPI_BAUDRATEPRESCALER_2,  SPI_BAUDRATEPRESCALER_4,  SPI_BAUDRATEPRESCALER_8,
        SPI_BAUDRATEPRESCALER_16, SPI_BAUDRATEPRESCALER_32, SPI_BAUDRATEPRESCALER_64,
        SPI_BAUDRATEPRESCALER_128, SPI_BAUDRATEPRESCALER_256,
    };
    uint32_t i;

    for (i = 0; i < 7U && (kernel >> (i + 1U)) > hz; i++) {
    }
    *actual = kernel >> (i + 1U);
    return presc[i];
}

/** @brief SPI master açar. */
periph_err_t periph_spi_open(pin_ref_t sck, pin_ref_t miso, pin_ref_t mosi, uint32_t hz, uint8_t mode,
                             uint8_t *inst, uint32_t *actual_hz)
{
    const pinmap_entry_t *es = NULL, *ei = NULL, *eo = NULL;
    bool busy = false;
    uint8_t n;
    periph_err_t err;

    if (mode > 3U || hz == 0U || (!present(miso) && !present(mosi))) {
        return PERIPH_ERR_ARG;
    }
    if (!has_func(sck, PF_SPI_SCK) || (present(miso) && !has_func(miso, PF_SPI_MISO)) ||
        (present(mosi) && !has_func(mosi, PF_SPI_MOSI))) {
        return PERIPH_ERR_NOFUNC;
    }
    for (n = 1; n < SPI_COUNT; n++) {
        es = pinmap_find(sck.port, sck.pin, PF_SPI_SCK, n);
        ei = present(miso) ? pinmap_find(miso.port, miso.pin, PF_SPI_MISO, n) : NULL;
        eo = present(mosi) ? pinmap_find(mosi.port, mosi.pin, PF_SPI_MOSI, n) : NULL;
        if (es != NULL && (!present(miso) || ei != NULL) && (!present(mosi) || eo != NULL)) {
            if (!s_spi[n].open) {
                break;
            }
            busy = true;
        }
    }
    if (n >= SPI_COUNT) {
        return busy ? PERIPH_ERR_BUSY : PERIPH_ERR_MISMATCH;
    }
    const pin_ref_t pins[3] = { sck, miso, mosi };
    err = claim_all(pins, 3);
    if (err != PERIPH_OK) {
        return err;
    }
    set_af(sck, es->af, false, GPIO_NOPULL);
    if (ei != NULL) {
        set_af(miso, ei->af, false, GPIO_NOPULL);
    }
    if (eo != NULL) {
        set_af(mosi, eo->af, false, GPIO_NOPULL);
    }

    spi_slot_t *s = &s_spi[n];
    const uint32_t kernel = spi_clock_enable(n);
    memset(&s->h, 0, sizeof s->h);
    s->h.Instance               = k_spi[n];
    s->h.Init.Mode              = SPI_MODE_MASTER;
    s->h.Init.Direction         = SPI_DIRECTION_2LINES;
    s->h.Init.DataSize          = SPI_DATASIZE_8BIT;
    s->h.Init.CLKPolarity       = (mode & 2U) ? SPI_POLARITY_HIGH : SPI_POLARITY_LOW;
    s->h.Init.CLKPhase          = (mode & 1U) ? SPI_PHASE_2EDGE : SPI_PHASE_1EDGE;
    s->h.Init.NSS               = SPI_NSS_SOFT;
    s->h.Init.BaudRatePrescaler = spi_prescaler(kernel, hz, actual_hz);
    s->h.Init.FirstBit          = SPI_FIRSTBIT_MSB;
    s->h.Init.TIMode            = SPI_TIMODE_DISABLE;
    s->h.Init.CRCCalculation    = SPI_CRCCALCULATION_DISABLE;
    s->h.Init.NSSPMode          = SPI_NSS_PULSE_DISABLE;
    s->h.Init.FifoThreshold     = SPI_FIFO_THRESHOLD_01DATA;
    s->h.Init.MasterKeepIOState = SPI_MASTER_KEEP_IO_STATE_ENABLE;   /* boştayken SCK seviyesi korunur */
    s->h.Init.IOSwap            = SPI_IO_SWAP_DISABLE;
    if (HAL_SPI_Init(&s->h) != HAL_OK) {
        for (int i = 0; i < 3; i++) {
            unclaim(pins[i]);
        }
        return PERIPH_ERR_HW;
    }
    s->open = true;
    s->sck = sck;
    s->miso = miso;
    s->mosi = mosi;
    *inst = n;
    return PERIPH_OK;
}

/** @brief Tam çift yönlü aktarım. */
periph_err_t periph_spi_transfer(uint8_t inst, const uint8_t *tx, uint8_t *rx, size_t n)
{
    static const uint8_t ff[PERIPH_XFER_MAX] = { [0 ... PERIPH_XFER_MAX - 1U] = 0xFF };
    static uint8_t sink[PERIPH_XFER_MAX];
    spi_slot_t *s = (inst < SPI_COUNT && s_spi[inst].open) ? &s_spi[inst] : NULL;
    HAL_StatusTypeDef st;

    if (s == NULL) {
        return PERIPH_ERR_CLOSED;
    }
    if (n == 0U || n > PERIPH_XFER_MAX) {
        return PERIPH_ERR_ARG;
    }
    st = HAL_SPI_TransmitReceive(&s->h, (uint8_t *)(tx != NULL ? tx : ff), rx != NULL ? rx : sink,
                                 (uint16_t)n, SPI_TIMEOUT_MS);
    if (st == HAL_OK) {
        return PERIPH_OK;
    }
    return (st == HAL_TIMEOUT) ? PERIPH_ERR_TIMEOUT : PERIPH_ERR_HW;
}

/** @brief SPI'yi kapatır, pinleri bırakır. */
void periph_spi_close(uint8_t inst)
{
    spi_slot_t *s = (inst < SPI_COUNT && s_spi[inst].open) ? &s_spi[inst] : NULL;

    if (s == NULL) {
        return;
    }
    (void)HAL_SPI_DeInit(&s->h);
    unclaim(s->sck);
    unclaim(s->miso);
    unclaim(s->mosi);
    s->open = false;
}

/* ======================================================================== */
/*  UART                                                                      */
/* ======================================================================== */

/** @brief Kesmeyle doldurulan alım halkası. */
typedef struct {
    bool              used;
    uint8_t           buf[UART_RING_SIZE];
    volatile uint16_t head;     /* ISR yazar */
    volatile uint16_t tail;     /* task okur */
} uart_ring_t;

/** @brief Açık UART. */
typedef struct {
    UART_HandleTypeDef h;
    bool               open;
    pin_ref_t          tx, rx;
    uart_ring_t       *ring;
} uart_slot_t;

/** @brief (US)ART örnek bilgisi. */
typedef struct {
    USART_TypeDef *u;
    IRQn_Type      irq;
} uart_info_t;

static const uart_info_t k_uart[UART_COUNT] = {
    [1]  = { USART1,  USART1_IRQn },  [2]  = { USART2, USART2_IRQn },
    [4]  = { UART4,   UART4_IRQn },   [5]  = { UART5,  UART5_IRQn },
    [6]  = { USART6,  USART6_IRQn },  [7]  = { UART7,  UART7_IRQn },
    [8]  = { UART8,   UART8_IRQn },   [9]  = { UART9,  UART9_IRQn },
    [10] = { USART10, USART10_IRQn },
};

static uart_slot_t s_uart[UART_COUNT];
static uart_ring_t s_rings[UART_RING_SLOTS];

/** @brief UART çevre birimi saatini açar. */
static void uart_clock_enable(uint8_t n)
{
    switch (n) {
    case 1:  __HAL_RCC_USART1_CLK_ENABLE();  break;
    case 2:  __HAL_RCC_USART2_CLK_ENABLE();  break;
    case 4:  __HAL_RCC_UART4_CLK_ENABLE();   break;
    case 5:  __HAL_RCC_UART5_CLK_ENABLE();   break;
    case 6:  __HAL_RCC_USART6_CLK_ENABLE();  break;
    case 7:  __HAL_RCC_UART7_CLK_ENABLE();   break;
    case 8:  __HAL_RCC_UART8_CLK_ENABLE();   break;
    case 9:  __HAL_RCC_UART9_CLK_ENABLE();   break;
    case 10: __HAL_RCC_USART10_CLK_ENABLE(); break;
    default: break;
    }
}

/**
 * @brief Ortak UART kesmesi: hata bayraklarını temizler, alınan baytı halkaya koyar
 *        (halka doluysa bayt atılır).
 */
static void uart_isr(uint8_t n)
{
    USART_TypeDef *u = k_uart[n].u;
    uart_ring_t *r = s_uart[n].ring;
    const uint32_t isr = u->ISR;

    if ((isr & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE)) != 0U) {
        u->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
    }
    if ((isr & USART_ISR_RXNE_RXFNE) != 0U) {
        const uint8_t c = (uint8_t)u->RDR;
        if (r != NULL) {
            const uint16_t next = (uint16_t)((r->head + 1U) % UART_RING_SIZE);
            if (next != r->tail) {
                r->buf[r->head] = c;
                r->head = next;
            }
        }
    }
}

/** @brief USART1 kesmesi. */   void USART1_IRQHandler(void)  { uart_isr(1); }
/** @brief USART2 kesmesi. */   void USART2_IRQHandler(void)  { uart_isr(2); }
/** @brief UART4 kesmesi. */    void UART4_IRQHandler(void)   { uart_isr(4); }
/** @brief UART5 kesmesi. */    void UART5_IRQHandler(void)   { uart_isr(5); }
/** @brief USART6 kesmesi. */   void USART6_IRQHandler(void)  { uart_isr(6); }
/** @brief UART7 kesmesi. */    void UART7_IRQHandler(void)   { uart_isr(7); }
/** @brief UART8 kesmesi. */    void UART8_IRQHandler(void)   { uart_isr(8); }
/** @brief UART9 kesmesi. */    void UART9_IRQHandler(void)   { uart_isr(9); }
/** @brief USART10 kesmesi. */  void USART10_IRQHandler(void) { uart_isr(10); }

/** @brief Açık UART yuvası ya da NULL. */
static uart_slot_t *uart_get(uint8_t inst)
{
    return (inst < UART_COUNT && s_uart[inst].open) ? &s_uart[inst] : NULL;
}

/** @brief UART açar. */
periph_err_t periph_uart_open(pin_ref_t tx, pin_ref_t rx, uint32_t baud, uint8_t *inst)
{
    const pinmap_entry_t *et = NULL, *er = NULL;
    uart_ring_t *ring = NULL;
    bool busy = false;
    uint8_t n;
    periph_err_t err;

    if (baud < 300U || baud > 10000000U || (!present(tx) && !present(rx))) {
        return PERIPH_ERR_ARG;
    }
    if ((present(tx) && !has_func(tx, PF_UART_TX)) || (present(rx) && !has_func(rx, PF_UART_RX))) {
        return PERIPH_ERR_NOFUNC;
    }
    for (n = 1; n < UART_COUNT; n++) {
        if (k_uart[n].u == NULL) {
            continue;
        }
        et = present(tx) ? pinmap_find(tx.port, tx.pin, PF_UART_TX, n) : NULL;
        er = present(rx) ? pinmap_find(rx.port, rx.pin, PF_UART_RX, n) : NULL;
        if ((!present(tx) || et != NULL) && (!present(rx) || er != NULL)) {
            if (!s_uart[n].open) {
                break;
            }
            busy = true;
        }
    }
    if (n >= UART_COUNT) {
        return busy ? PERIPH_ERR_BUSY : PERIPH_ERR_MISMATCH;
    }
    for (int i = 0; i < UART_RING_SLOTS && ring == NULL; i++) {
        ring = s_rings[i].used ? NULL : &s_rings[i];
    }
    if (ring == NULL) {
        return PERIPH_ERR_BUSY;                     /* en fazla 3 UART */
    }
    const pin_ref_t pins[2] = { tx, rx };
    err = claim_all(pins, 2);
    if (err != PERIPH_OK) {
        return err;
    }
    if (et != NULL) {
        set_af(tx, et->af, false, GPIO_NOPULL);
    }
    if (er != NULL) {
        set_af(rx, er->af, false, GPIO_PULLUP);
    }

    uart_slot_t *s = &s_uart[n];
    uart_clock_enable(n);
    memset(&s->h, 0, sizeof s->h);
    s->h.Instance            = k_uart[n].u;
    s->h.Init.BaudRate       = baud;
    s->h.Init.WordLength     = UART_WORDLENGTH_8B;
    s->h.Init.StopBits       = UART_STOPBITS_1;
    s->h.Init.Parity         = UART_PARITY_NONE;
    s->h.Init.Mode           = (et != NULL && er != NULL) ? UART_MODE_TX_RX : (et != NULL ? UART_MODE_TX : UART_MODE_RX);
    s->h.Init.HwFlowCtl      = UART_HWCONTROL_NONE;
    s->h.Init.OverSampling   = UART_OVERSAMPLING_16;
    s->h.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
    s->h.Init.ClockPrescaler = UART_PRESCALER_DIV1;
    if (HAL_UART_Init(&s->h) != HAL_OK) {
        unclaim(tx);
        unclaim(rx);
        return PERIPH_ERR_HW;
    }
    ring->used = true;
    ring->head = ring->tail = 0;
    s->ring = ring;
    s->tx = tx;
    s->rx = rx;
    s->open = true;
    if (er != NULL) {
        k_uart[n].u->CR1 |= USART_CR1_RXNEIE_RXFNEIE;
        HAL_NVIC_SetPriority(k_uart[n].irq, UART_IRQ_PRIO, 0);
        HAL_NVIC_EnableIRQ(k_uart[n].irq);
    }
    *inst = n;
    return PERIPH_OK;
}

/** @brief Bloklayarak gönderir. */
periph_err_t periph_uart_write(uint8_t inst, const uint8_t *d, size_t n)
{
    uart_slot_t *s = uart_get(inst);
    HAL_StatusTypeDef st;

    if (s == NULL) {
        return PERIPH_ERR_CLOSED;
    }
    if (!present(s->tx)) {
        return PERIPH_ERR_ARG;
    }
    st = HAL_UART_Transmit(&s->h, (uint8_t *)d, (uint16_t)n,
                           100U + (uint32_t)((n * 10000U) / s->h.Init.BaudRate));
    return (st == HAL_OK) ? PERIPH_OK : (st == HAL_TIMEOUT ? PERIPH_ERR_TIMEOUT : PERIPH_ERR_HW);
}

/** @brief Halkadan veri alır. */
size_t periph_uart_read(uint8_t inst, uint8_t *d, size_t max)
{
    uart_slot_t *s = uart_get(inst);
    size_t n = 0;

    if (s == NULL) {
        return 0;
    }
    while (n < max && s->ring->tail != s->ring->head) {
        d[n++] = s->ring->buf[s->ring->tail];
        s->ring->tail = (uint16_t)((s->ring->tail + 1U) % UART_RING_SIZE);
    }
    return n;
}

/** @brief Bekleyen bayt sayısı. */
size_t periph_uart_available(uint8_t inst)
{
    uart_slot_t *s = uart_get(inst);

    if (s == NULL) {
        return 0;
    }
    return (size_t)((s->ring->head + UART_RING_SIZE - s->ring->tail) % UART_RING_SIZE);
}

/** @brief UART'ı kapatır, pinleri bırakır. */
void periph_uart_close(uint8_t inst)
{
    uart_slot_t *s = uart_get(inst);

    if (s == NULL) {
        return;
    }
    HAL_NVIC_DisableIRQ(k_uart[inst].irq);
    (void)HAL_UART_DeInit(&s->h);
    s->ring->used = false;
    s->ring = NULL;
    unclaim(s->tx);
    unclaim(s->rx);
    s->open = false;
}

/* ======================================================================== */
/*  Genel                                                                     */
/* ======================================================================== */

/** @brief Script bitince tüm çevre birimlerini kapatır. */
void periph_release_all(void)
{
    for (uint8_t i = 1; i < I2C_COUNT; i++) {
        periph_i2c_close(i);
    }
    for (uint8_t i = 1; i < SPI_COUNT; i++) {
        periph_spi_close(i);
    }
    for (uint8_t i = 1; i < UART_COUNT; i++) {
        periph_uart_close(i);
    }
    for (int i = 0; i < PWM_MAX; i++) {
        if (s_pwm[i].used) {
            pwm_off(&s_pwm[i]);
        }
    }
    dac_release();
    for (uint8_t n = 1; n <= 2U; n++) {
        if (s_adc_ready[n]) {
            (void)HAL_ADC_DeInit(&s_adc[n]);
            s_adc_ready[n] = false;
        }
    }
}
