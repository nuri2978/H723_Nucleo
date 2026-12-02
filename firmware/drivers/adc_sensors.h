/**
 * @file    adc_sensors.h
 * @brief   ADC3 ile dahili sıcaklık sensörü ve VREFINT ölçümü.
 */
#ifndef ADC_SENSORS_H
#define ADC_SENSORS_H

#include <stdbool.h>
#include <stdint.h>

/** @brief ADC3'ü başlatır ve kalibre eder. */
bool adc_sensors_init(void);

/**
 * @brief Sıcaklık ve VDDA'yı ölçer (fabrika kalibrasyonu ile).
 * @param[out] temp_x10  Sıcaklık, 0.1 °C biriminde
 * @param[out] vdda_mv   VDDA, mV
 * @return Ölçüm başarılıysa true
 */
bool adc_sensors_read(int32_t *temp_x10, uint32_t *vdda_mv);

#endif /* ADC_SENSORS_H */
