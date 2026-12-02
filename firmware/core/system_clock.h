/**
 * @file    system_clock.h
 * @brief   Sistem saati, güç ve flash bekleme durumu yapılandırması.
 */
#ifndef SYSTEM_CLOCK_H
#define SYSTEM_CLOCK_H

#include <stdbool.h>

/**
 * @brief  PLL1'i HSE (8 MHz bypass) kaynağından kurar.
 *         CPUFREQ_BOOST option bit'i set ise 550 MHz, değilse 520 MHz.
 *         AXI/AHB = CPU/2, APBx = AHB/2.
 */
void system_clock_init(void);

/** @brief 550 MHz boost modunun etkin olup olmadığını döndürür. */
bool system_clock_is_boost(void);

#endif /* SYSTEM_CLOCK_H */
