/**
 * @file    hal_timebase.c
 * @brief   HAL tick kaynağı olarak TIM6 (1 kHz). SysTick FreeRTOS'a ayrılmıştır.
 *
 * HAL_InitTick, HAL_Init() ve HAL_RCC_ClockConfig() tarafından çağrılır;
 * her çağrıda yeni APB1 saatine göre bölücü yeniden hesaplanır.
 */
#include "stm32h7xx_hal.h"

/**
 * @brief APB1 zamanlayıcı saatini hesaplar (APB bölücü != 1 ise PCLK1 x 2).
 */
static uint32_t tim6_kernel_clock(void)
{
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();

    return ((RCC->D2CFGR & RCC_D2CFGR_D2PPRE1) == 0U) ? pclk1 : 2U * pclk1;
}

/**
 * @brief TIM6'yı 1 ms periyotla kesme üretecek şekilde kurar.
 * @param TickPriority NVIC önceliği
 */
HAL_StatusTypeDef HAL_InitTick(uint32_t TickPriority)
{
    if (TickPriority >= (1UL << __NVIC_PRIO_BITS)) {
        return HAL_ERROR;
    }

    __HAL_RCC_TIM6_CLK_ENABLE();
    TIM6->CR1 = 0;
    TIM6->PSC = (tim6_kernel_clock() / 1000000U) - 1U;   /* 1 MHz */
    TIM6->ARR = 1000U - 1U;                              /* 1 kHz */
    TIM6->EGR = TIM_EGR_UG;
    TIM6->SR  = 0;
    TIM6->DIER = TIM_DIER_UIE;
    TIM6->CR1 = TIM_CR1_CEN;

    HAL_NVIC_SetPriority(TIM6_DAC_IRQn, TickPriority, 0U);
    HAL_NVIC_EnableIRQ(TIM6_DAC_IRQn);
    uwTickPrio = TickPriority;
    return HAL_OK;
}

/** @brief HAL tick'ini durdurur (TIM6 kesmesini maskeler). */
void HAL_SuspendTick(void)
{
    TIM6->DIER &= ~TIM_DIER_UIE;
}

/** @brief HAL tick'ini yeniden başlatır. */
void HAL_ResumeTick(void)
{
    TIM6->DIER |= TIM_DIER_UIE;
}

/** @brief TIM6 güncelleme kesmesi: HAL tick sayacını artırır. */
void TIM6_DAC_IRQHandler(void)
{
    if ((TIM6->SR & TIM_SR_UIF) != 0U) {
        TIM6->SR = ~TIM_SR_UIF;
        HAL_IncTick();
    }
}
