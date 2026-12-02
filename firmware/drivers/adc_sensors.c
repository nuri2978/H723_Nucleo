/**
 * @file    adc_sensors.c
 * @brief   ADC3 (H72x'te 12 bit) ile TS ve VREFINT okuma.
 *
 * Kalibrasyon değerleri 16 bit çözünürlükte ve VDDA = 3.3 V'ta ölçülmüştür:
 *   VDDA   = 3300 mV * VREFINT_CAL / VREFINT_raw16
 *   T      = (TS_raw16 * VDDA/3300 - TS_CAL1) * (T2 - T1) / (TS_CAL2 - TS_CAL1) + T1
 */
#include "drivers/adc_sensors.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include "stm32h7xx_hal.h"
#include "stm32h7xx_ll_adc.h"

#define ADC_SAMPLE_COUNT 8U

static ADC_HandleTypeDef s_adc;
static SemaphoreHandle_t s_lock;        /* ADC3: Monitor ve script'ler paylaşır */

/**
 * @brief ADC3 saatini ve periferini yapılandırır, ofset kalibrasyonu yapar.
 */
bool adc_sensors_init(void)
{
    RCC_PeriphCLKInitTypeDef pclk = {0};

    pclk.PeriphClockSelection = RCC_PERIPHCLK_ADC;
    pclk.AdcClockSelection    = RCC_ADCCLKSOURCE_CLKP;      /* per_ck = HSI 64 MHz */
    if (HAL_RCCEx_PeriphCLKConfig(&pclk) != HAL_OK) {
        return false;
    }
    __HAL_RCC_ADC3_CLK_ENABLE();

    s_lock = xSemaphoreCreateMutex();
    s_adc.Instance                   = ADC3;
    s_adc.Init.ClockPrescaler        = ADC_CLOCK_ASYNC_DIV4;  /* 16 MHz */
    s_adc.Init.Resolution            = ADC_RESOLUTION_12B;
    s_adc.Init.DataAlign             = ADC3_DATAALIGN_RIGHT;
    s_adc.Init.ScanConvMode          = ADC_SCAN_DISABLE;
    s_adc.Init.EOCSelection          = ADC_EOC_SINGLE_CONV;
    s_adc.Init.LowPowerAutoWait      = DISABLE;
    s_adc.Init.ContinuousConvMode    = DISABLE;
    s_adc.Init.NbrOfConversion       = 1;
    s_adc.Init.DiscontinuousConvMode = DISABLE;
    s_adc.Init.ExternalTrigConv      = ADC_SOFTWARE_START;
    s_adc.Init.ExternalTrigConvEdge  = ADC_EXTERNALTRIGCONVEDGE_NONE;
    s_adc.Init.DMAContinuousRequests = DISABLE;
    s_adc.Init.SamplingMode          = ADC_SAMPLING_MODE_NORMAL;
    s_adc.Init.ConversionDataManagement = ADC_CONVERSIONDATA_DR;
    s_adc.Init.Overrun               = ADC_OVR_DATA_OVERWRITTEN;
    s_adc.Init.OversamplingMode      = DISABLE;
    if (HAL_ADC_Init(&s_adc) != HAL_OK) {
        return false;
    }
    return HAL_ADCEx_Calibration_Start(&s_adc, ADC_CALIB_OFFSET, ADC_SINGLE_ENDED) == HAL_OK;
}

/**
 * @brief Tek kanalı birkaç kez dönüştürüp ortalamasını alır.
 * @param channel ADC kanalı
 * @param[out] raw Ortalama ham değer (12 bit)
 */
static bool adc_read_channel(uint32_t channel, uint32_t *raw)
{
    ADC_ChannelConfTypeDef ch = {0};
    uint32_t sum = 0;

    ch.Channel      = channel;
    ch.Rank         = ADC_REGULAR_RANK_1;
    ch.SamplingTime = ADC3_SAMPLETIME_640CYCLES_5;   /* TS için >= 9 µs */
    ch.SingleDiff   = ADC_SINGLE_ENDED;
    ch.OffsetNumber = ADC_OFFSET_NONE;
    if (HAL_ADC_ConfigChannel(&s_adc, &ch) != HAL_OK) {
        return false;
    }

    for (uint32_t i = 0; i < ADC_SAMPLE_COUNT; i++) {
        if (HAL_ADC_Start(&s_adc) != HAL_OK ||
            HAL_ADC_PollForConversion(&s_adc, 5U) != HAL_OK) {
            HAL_ADC_Stop(&s_adc);
            return false;
        }
        sum += HAL_ADC_GetValue(&s_adc);
    }
    HAL_ADC_Stop(&s_adc);
    *raw = sum / ADC_SAMPLE_COUNT;
    return true;
}

/**
 * @brief VREFINT ve TS kanallarını okuyup kalibre edilmiş değerleri hesaplar.
 */
bool adc_sensors_read(int32_t *temp_x10, uint32_t *vdda_mv)
{
    uint32_t vref_raw, ts_raw;
    bool ok;

    if (s_lock == NULL) {
        return false;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    ok = adc_read_channel(ADC_CHANNEL_VREFINT, &vref_raw) &&
         adc_read_channel(ADC_CHANNEL_TEMPSENSOR, &ts_raw) && vref_raw != 0U;
    xSemaphoreGive(s_lock);
    if (!ok) {
        return false;
    }

    const uint32_t vref16 = vref_raw << 4;                       /* 12 -> 16 bit */
    const uint32_t vdda   = (VREFINT_CAL_VREF * (uint32_t)(*VREFINT_CAL_ADDR)) / vref16;
    const int32_t  ts16   = (int32_t)(((ts_raw << 4) * vdda) / TEMPSENSOR_CAL_VREFANALOG);
    const int32_t  cal1   = (int32_t)(*TEMPSENSOR_CAL1_ADDR);
    const int32_t  cal2   = (int32_t)(*TEMPSENSOR_CAL2_ADDR);
    const int32_t  t1     = TEMPSENSOR_CAL1_TEMP;
    const int32_t  t2     = TEMPSENSOR_CAL2_TEMP;

    if (cal2 == cal1) {
        return false;
    }
    *vdda_mv  = vdda;
    *temp_x10 = ((ts16 - cal1) * (t2 - t1) * 10) / (cal2 - cal1) + t1 * 10;
    return true;
}

/**
 * @brief ADC3 kanalını mutex altında okur.
 */
bool adc_sensors_read_channel(uint32_t channel, uint32_t *raw12)
{
    bool ok;

    if (s_lock == NULL) {
        return false;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    ok = adc_read_channel(channel, raw12);
    xSemaphoreGive(s_lock);
    return ok;
}
