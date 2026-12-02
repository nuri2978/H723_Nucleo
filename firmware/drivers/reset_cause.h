/**
 * @file    reset_cause.h
 * @brief   RCC_RSR üzerinden son reset sebebinin tespiti.
 */
#ifndef RESET_CAUSE_H
#define RESET_CAUSE_H

/** @brief RCC_RSR'yi okur, sebebi saklar ve bayrakları temizler. Açılışta bir kez. */
void reset_cause_capture(void);

/** @brief Okunabilir reset sebebi (ör. "Power-on", "Yazılım", "IWDG"). */
const char *reset_cause_str(void);

/** @brief Reset sebebini açıklamayla değiştirir (ör. önceki açılıştaki hata türü). */
void reset_cause_override(const char *cause);

#endif /* RESET_CAUSE_H */
