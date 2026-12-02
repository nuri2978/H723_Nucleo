/**
 * @file    reset_cause.c
 * @brief   Reset sebebi. POR sırasında PIN/BOR bayrakları da set olduğundan
 *          kontrol sırası önemlidir.
 */
#include "drivers/reset_cause.h"
#include "stm32h7xx_hal.h"

static const char *s_cause = "Bilinmiyor";

/**
 * @brief RSR bayraklarını öncelik sırasıyla yorumlar ve temizler.
 */
void reset_cause_capture(void)
{
    uint32_t rsr = RCC->RSR;

    if (rsr & RCC_RSR_PORRSTF)        { s_cause = "Power-on"; }
    else if (rsr & RCC_RSR_BORRSTF)   { s_cause = "Brown-out"; }
    else if (rsr & RCC_RSR_IWDG1RSTF) { s_cause = "IWDG"; }
    else if (rsr & RCC_RSR_WWDG1RSTF) { s_cause = "WWDG"; }
    else if (rsr & RCC_RSR_SFTRSTF)   { s_cause = "Yazılım"; }
    else if (rsr & RCC_RSR_LPWRRSTF)  { s_cause = "Düşük güç"; }
    else if (rsr & RCC_RSR_PINRSTF)   { s_cause = "Reset pini"; }

    RCC->RSR |= RCC_RSR_RMVF;
}

/**
 * @brief Saklanan reset sebebini döndürür.
 */
const char *reset_cause_str(void)
{
    return s_cause;
}
