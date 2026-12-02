/**
 * @file    system_clock.c
 * @brief   STM32H723 saat ağacı: HSE 8 MHz -> PLL1 -> 520/550 MHz CPU.
 *
 * 550 MHz için RM0468'e göre VOS0 + CPUFREQ_BOOST option bit'i gerekir.
 * Option bit'i yazılımdan değiştirmiyoruz (README: STM32CubeProgrammer ile).
 */
#include "core/system_clock.h"
#include "stm32h7xx_hal.h"

/**
 * @brief Option byte'larda CPU frekans boost bit'inin set olup olmadığını okur.
 */
bool system_clock_is_boost(void)
{
    return (FLASH->OPTSR2_CUR & FLASH_OPTSR2_CPUFREQ_BOOST) != 0U;
}

/**
 * @brief Saat kurulumu başarısız olursa sistemi güvenli şekilde durdurur.
 */
static void clock_fatal(void)
{
    __disable_irq();
    for (;;) { }
}

/**
 * @brief Güç kaynağını, voltaj ölçeğini, PLL1'i ve bus bölücülerini ayarlar.
 */
void system_clock_init(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clk = {0};
    const bool boost = system_clock_is_boost();

    /* H723'te SMPS yok: LDO. VOS0 = en yüksek performans. */
    HAL_PWREx_ConfigSupply(PWR_LDO_SUPPLY);
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE0);
    while (!__HAL_PWR_GET_FLAG(PWR_FLAG_VOSRDY)) { }

    /* LSE: RTC için (NUCLEO'da X2 32.768 kHz kristali). */
    HAL_PWR_EnableBkUpAccess();
    __HAL_RCC_LSEDRIVE_CONFIG(RCC_LSEDRIVE_MEDIUMLOW);

    /* HSE 8 MHz / M=4 => 2 MHz PLL girişi; N=275 (550) veya 260 (520). */
    osc.OscillatorType      = RCC_OSCILLATORTYPE_HSE | RCC_OSCILLATORTYPE_LSE | RCC_OSCILLATORTYPE_HSI48;
    osc.HSEState            = RCC_HSE_BYPASS;
    osc.LSEState            = RCC_LSE_ON;
    osc.HSI48State          = RCC_HSI48_ON;          /* RNG kaynağı */
    osc.PLL.PLLState        = RCC_PLL_ON;
    osc.PLL.PLLSource       = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLM            = 4;
    osc.PLL.PLLN            = boost ? 275 : 260;
    osc.PLL.PLLP            = 1;
    osc.PLL.PLLQ            = 10;
    osc.PLL.PLLR            = 2;
    osc.PLL.PLLRGE          = RCC_PLL1VCIRANGE_1;    /* 2-4 MHz */
    osc.PLL.PLLVCOSEL       = RCC_PLL1VCOWIDE;
    osc.PLL.PLLFRACN        = 0;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
        /* LSE kalkmazsa (kristal yoksa) LSE'siz tekrar dene. */
        osc.OscillatorType &= ~RCC_OSCILLATORTYPE_LSE;
        osc.LSEState = RCC_LSE_OFF;
        if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
            clock_fatal();
        }
    }

    clk.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 |
                         RCC_CLOCKTYPE_PCLK2 | RCC_CLOCKTYPE_D3PCLK1 | RCC_CLOCKTYPE_D1PCLK1;
    clk.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    clk.SYSCLKDivider  = RCC_SYSCLK_DIV1;
    clk.AHBCLKDivider  = RCC_HCLK_DIV2;
    clk.APB3CLKDivider = RCC_APB3_DIV2;
    clk.APB1CLKDivider = RCC_APB1_DIV2;
    clk.APB2CLKDivider = RCC_APB2_DIV2;
    clk.APB4CLKDivider = RCC_APB4_DIV2;
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_3) != HAL_OK) {
        clock_fatal();
    }
}
