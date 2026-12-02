/**
 * @file    bl_hw.c
 * @brief   Bootloader donanım katmanı (HAL, RTOS yok, cache kapalı).
 *
 * Saat: reset sonrası HSI 64 MHz olduğu gibi kullanılır. PLL kurulmaz; böylece
 * uygulamaya geçişte saat ağacı reset durumundadır.
 */
#include "bl_hw.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "stm32h7xx_hal.h"
#include "app_header.h"

static UART_HandleTypeDef s_uart;

/** @brief HAL tick: varsayılan SysTick (HAL_InitTick weak). */
void SysTick_Handler(void)
{
    HAL_IncTick();
}

/** @brief Kurtarılamaz hata: sonsuz döngü. */
void HardFault_Handler(void)
{
    for (;;) {
    }
}

/** @brief USART3 (PD8/PD9, AF7) ve LD2 (PE1) hazırlığı. */
void bl_hw_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    HAL_Init();

    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_USART3_CLK_ENABLE();

    gpio.Pin       = GPIO_PIN_8 | GPIO_PIN_9;
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = GPIO_PULLUP;
    gpio.Speed     = GPIO_SPEED_FREQ_LOW;
    gpio.Alternate = GPIO_AF7_USART3;
    HAL_GPIO_Init(GPIOD, &gpio);

    gpio.Pin       = GPIO_PIN_1;
    gpio.Mode      = GPIO_MODE_OUTPUT_PP;
    gpio.Pull      = GPIO_NOPULL;
    gpio.Alternate = 0;
    HAL_GPIO_Init(GPIOE, &gpio);

    s_uart.Instance            = USART3;
    s_uart.Init.BaudRate       = 115200;
    s_uart.Init.WordLength     = UART_WORDLENGTH_8B;
    s_uart.Init.StopBits       = UART_STOPBITS_1;
    s_uart.Init.Parity         = UART_PARITY_NONE;
    s_uart.Init.Mode           = UART_MODE_TX_RX;
    s_uart.Init.HwFlowCtl      = UART_HWCONTROL_NONE;
    s_uart.Init.OverSampling   = UART_OVERSAMPLING_16;
    s_uart.AdvancedInit.AdvFeatureInit       = UART_ADVFEATURE_RXOVERRUNDISABLE_INIT;
    s_uart.AdvancedInit.OverrunDisable       = UART_ADVFEATURE_OVERRUN_DISABLE;
    HAL_UART_Init(&s_uart);
}

/** @brief Bir bayt okur (polling). */
int bl_uart_getc(uint32_t timeout_ms)
{
    const uint32_t t0 = HAL_GetTick();

    do {
        if ((USART3->ISR & USART_ISR_RXNE_RXFNE) != 0U) {
            return (int)(USART3->RDR & 0xFFU);
        }
        if ((USART3->ISR & (USART_ISR_FE | USART_ISR_NE | USART_ISR_PE)) != 0U) {
            USART3->ICR = USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
        }
    } while ((HAL_GetTick() - t0) < timeout_ms);
    return -1;
}

/** @brief Bir bayt gönderir. */
void bl_uart_putc(uint8_t c)
{
    while ((USART3->ISR & USART_ISR_TXE_TXFNF) == 0U) {
    }
    USART3->TDR = c;
}

/** @brief Metin gönderir. */
void bl_puts(const char *s)
{
    for (; *s != '\0'; s++) {
        if (*s == '\n') {
            bl_uart_putc('\r');
        }
        bl_uart_putc((uint8_t)*s);
    }
}

/** @brief Biçimli çıktı. */
void bl_printf(const char *fmt, ...)
{
    char buf[160];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    bl_puts(buf);
}

/** @brief LD2'yi ters çevirir. */
void bl_led_toggle(void)
{
    HAL_GPIO_TogglePin(GPIOE, GPIO_PIN_1);
}

/** @brief Uygulama sektörünü siler. */
bool bl_flash_erase_sector(uint32_t sector)
{
    FLASH_EraseInitTypeDef er = {0};
    uint32_t bad = 0;
    HAL_StatusTypeDef st;

    if (sector < APP_FIRST_SECTOR || sector >= APP_FIRST_SECTOR + APP_SECTOR_COUNT) {
        return false;           /* bootloader ve depolama sektörleri korunur */
    }
    er.TypeErase    = FLASH_TYPEERASE_SECTORS;
    er.Banks        = FLASH_BANK_1;
    er.Sector       = sector;
    er.NbSectors    = 1;
    er.VoltageRange = FLASH_VOLTAGE_RANGE_3;
    HAL_FLASH_Unlock();
    st = HAL_FLASHEx_Erase(&er, &bad);
    HAL_FLASH_Lock();
    return st == HAL_OK;
}

/** @brief Flash kelimesi yazar ve okuyarak doğrular. */
bool bl_flash_write_word(uint32_t addr, const uint8_t data[32])
{
    uint32_t words[8];
    HAL_StatusTypeDef st;

    if (addr < APP_FLASH_BASE || addr + 32U > APP_FLASH_BASE + APP_FLASH_MAX_SIZE || (addr & 31U) != 0U) {
        return false;
    }
    memcpy(words, data, sizeof words);
    HAL_FLASH_Unlock();
    st = HAL_FLASH_Program(FLASH_TYPEPROGRAM_FLASHWORD, addr, (uint32_t)words);
    HAL_FLASH_Lock();
    return st == HAL_OK && memcmp((const void *)addr, data, 32) == 0;
}

/**
 * @brief Kesmeleri, SysTick'i ve periferleri reset durumuna döndürüp uygulamaya
 *        atlar. Vektör tablosu ve MSP uygulamanınkiyle değiştirilir.
 */
void bl_jump_to_app(uint32_t base)
{
    const uint32_t sp = *(const volatile uint32_t *)base;
    const uint32_t pc = *(const volatile uint32_t *)(base + 4U);

    while ((USART3->ISR & USART_ISR_TC) == 0U) {
    }
    __disable_irq();
    HAL_UART_DeInit(&s_uart);
    HAL_GPIO_DeInit(GPIOE, GPIO_PIN_1);
    HAL_RCC_DeInit();
    SysTick->CTRL = 0;
    SysTick->LOAD = 0;
    SysTick->VAL  = 0;
    for (uint32_t i = 0; i < 8U; i++) {
        NVIC->ICER[i] = 0xFFFFFFFFUL;
        NVIC->ICPR[i] = 0xFFFFFFFFUL;
    }
    SCB->VTOR = base;
    __DSB();
    __ISB();
    __set_MSP(sp);
    __enable_irq();
    ((void (*)(void))pc)();
    for (;;) {
    }
}
