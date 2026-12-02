/**
 * @file    port_h7.c
 * @brief   STM32H7 port'u: sistem, konsol UART, flash, uygulamaya geçiş, RTC,
 *          sensörler ve NUCLEO-H723ZG kart fonksiyonları (port.h sözleşmesi).
 */
#include "port.h"

#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "stm32h7xx_hal.h"

#include "adc_sensors.h"
#include "board.h"
#include "flash_onchip.h"
#include "mpu_cache.h"
#include "rng.h"
#include "system_clock.h"
#include "util/timeconv.h"

#define UART_IRQ_PRIO  6

/* Linker script sembolleri */
extern uint32_t __flash_vectors[];
extern uint32_t _sitcm[], _eitcm[], _siitcm[];
extern uint32_t _sdtcm_bss[], _edtcm_bss[];

static UART_HandleTypeDef s_uart;
static port_rx_fn         s_rx;
static RTC_HandleTypeDef  s_rtc;
static bool               s_has_rtc;
static const char        *s_reset_cause = "Bilinmiyor";

/* ======================================================================== */
/*  Sistem                                                                    */
/* ======================================================================== */

/** @brief ITCM kodunu flash'tan kopyalar, DTCM .bss'yi sıfırlar. */
void port_early_init(void)
{
    const size_t itcm_len = (size_t)((uintptr_t)_eitcm - (uintptr_t)_sitcm);
    const size_t dtcm_len = (size_t)((uintptr_t)_edtcm_bss - (uintptr_t)_sdtcm_bss);

    memcpy(_sitcm, _siitcm, itcm_len);
    memset(_sdtcm_bss, 0, dtcm_len);
    __DSB();
    __ISB();
}

/** @brief RCC_RSR bayraklarını yorumlar ve temizler (POR'da PIN/BOR da set olur). */
static void capture_reset_cause(void)
{
    const uint32_t rsr = RCC->RSR;

    if (rsr & RCC_RSR_PORRSTF)        { s_reset_cause = "Güç açma"; }
    else if (rsr & RCC_RSR_BORRSTF)   { s_reset_cause = "Brown-out"; }
    else if (rsr & RCC_RSR_IWDG1RSTF) { s_reset_cause = "IWDG"; }
    else if (rsr & RCC_RSR_WWDG1RSTF) { s_reset_cause = "WWDG"; }
    else if (rsr & RCC_RSR_SFTRSTF)   { s_reset_cause = "Yazılım"; }
    else if (rsr & RCC_RSR_LPWRRSTF)  { s_reset_cause = "Düşük güç"; }
    else if (rsr & RCC_RSR_PINRSTF)   { s_reset_cause = "Reset pini"; }
    RCC->RSR |= RCC_RSR_RMVF;
}

/** @brief Kart LED'leri ve butonu. */
static void board_gpio_init(void)
{
    GPIO_InitTypeDef gpio = {0};

    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();

    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    gpio.Pin   = LED1_PIN;
    HAL_GPIO_Init(LED1_PORT, &gpio);
    gpio.Pin   = LED2_PIN;
    HAL_GPIO_Init(LED2_PORT, &gpio);
    gpio.Pin   = LED3_PIN;
    HAL_GPIO_Init(LED3_PORT, &gpio);
    HAL_GPIO_WritePin(LED3_PORT, LED3_PIN, GPIO_PIN_RESET);

    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pin  = BTN1_PIN;
    HAL_GPIO_Init(BTN1_PORT, &gpio);
}

/** @brief Saat, cache/MPU, HAL, DWT sayacı, kart GPIO'ları ve RNG. */
void port_init(void)
{
    SCB->VTOR = (uint32_t)__flash_vectors;
    mpu_cache_init();
    HAL_Init();
    system_clock_init();

    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->LAR = 0xC5ACCE55UL;            /* Cortex-M7 DWT kilidi */
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    capture_reset_cause();
    board_gpio_init();
    rng_init();
}

/** @brief Çekirdek saati. */
uint32_t port_cpu_hz(void)
{
    return SystemCoreClock;
}

/** @brief DWT çevrim sayacı. */
uint32_t port_cycles(void)
{
    return DWT->CYCCNT;
}

/** @brief D-cache'i RAM'e yazıp reset atar (SRAM4'teki bayraklar kaybolmasın). */
void port_reset(void)
{
    SCB_CleanDCache();
    __DSB();
    NVIC_SystemReset();
    for (;;) { }
}

/** @brief Reset sebebi. */
const char *port_reset_cause(void)
{
    return s_reset_cause;
}

/** @brief 96 bit UID. */
void port_device_id(char *out, size_t cap)
{
    snprintf(out, cap, "%08lX%08lX%08lX", (unsigned long)HAL_GetUIDw2(), (unsigned long)HAL_GetUIDw1(),
             (unsigned long)HAL_GetUIDw0());
}

/* ======================================================================== */
/*  Konsol UART (USART3, ST-Link VCP)                                         */
/* ======================================================================== */

/** @brief USART3'ü (PD8/PD9, AF7) başlatır, RX kesmesini açar. */
void port_console_init(uint32_t baud, port_rx_fn rx)
{
    GPIO_InitTypeDef gpio = {0};
    RCC_PeriphCLKInitTypeDef pclk = {0};

    s_rx = rx;
    pclk.PeriphClockSelection      = RCC_PERIPHCLK_USART3;
    pclk.Usart234578ClockSelection = RCC_USART234578CLKSOURCE_D2PCLK1;
    HAL_RCCEx_PeriphCLKConfig(&pclk);

    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_USART3_CLK_ENABLE();
    gpio.Pin       = GPIO_PIN_8 | GPIO_PIN_9;
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = GPIO_PULLUP;
    gpio.Speed     = GPIO_SPEED_FREQ_LOW;
    gpio.Alternate = GPIO_AF7_USART3;
    HAL_GPIO_Init(GPIOD, &gpio);

    s_uart.Instance          = CONSOLE_UART;
    s_uart.Init.BaudRate     = baud;
    s_uart.Init.WordLength   = UART_WORDLENGTH_8B;
    s_uart.Init.StopBits     = UART_STOPBITS_1;
    s_uart.Init.Parity       = UART_PARITY_NONE;
    s_uart.Init.Mode         = UART_MODE_TX_RX;
    s_uart.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
    s_uart.Init.OverSampling = UART_OVERSAMPLING_16;
    HAL_UART_Init(&s_uart);

    CONSOLE_UART->CR1 |= USART_CR1_RXNEIE_RXFNEIE;
    HAL_NVIC_SetPriority(USART3_IRQn, UART_IRQ_PRIO, 0);
    HAL_NVIC_EnableIRQ(USART3_IRQn);
}

/** @brief USART3 kesmesi: alınan baytı callback'e verir, hata bayraklarını temizler. */
void USART3_IRQHandler(void)
{
    const uint32_t isr = CONSOLE_UART->ISR;

    if ((isr & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE)) != 0U) {
        CONSOLE_UART->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
    }
    if ((isr & USART_ISR_RXNE_RXFNE) != 0U) {
        const uint8_t c = (uint8_t)CONSOLE_UART->RDR;
        if (s_rx != NULL) {
            s_rx(c);
        }
    }
}

/** @brief Register seviyesinde bekleyerek yazar (kesmesiz bağlamda da çalışır). */
void port_console_write(const void *data, size_t len)
{
    const uint8_t *p = data;

    for (size_t i = 0; i < len; i++) {
        while ((CONSOLE_UART->ISR & USART_ISR_TXE_TXFNF) == 0U) { }
        CONSOLE_UART->TDR = p[i];
    }
    while ((CONSOLE_UART->ISR & USART_ISR_TC) == 0U) { }
}

/* ======================================================================== */
/*  Flash                                                                     */
/* ======================================================================== */

/** @brief H723: tüm sektörler 128 KB. */
uint32_t port_flash_sector_size(uint32_t addr)
{
    return (addr >= PORT_FLASH_BASE && addr < PORT_FLASH_BASE + PORT_FLASH_SIZE) ? FLASH_SECTOR_SIZE : 0U;
}

/** @brief Sektörleri siler (bootloader bölgesi korunur). */
int port_flash_erase(uint32_t addr, uint32_t len)
{
    for (uint32_t a = addr; a < addr + len; a += FLASH_SECTOR_SIZE) {
        const int r = flash_erase_sector(a);
        if (r != 0) {
            return r;
        }
    }
    return 0;
}

/** @brief 32 baytlık kelimeler halinde yazar ve doğrular. */
int port_flash_write(uint32_t addr, const void *data, size_t len)
{
    return flash_program(addr, data, len);
}

/* ======================================================================== */
/*  Uygulamaya geçiş                                                          */
/* ======================================================================== */

/** @brief MSP/VTOR'u uygulamanınkine ayarlar ve Reset_Handler'ına atlar. */
void port_jump(uint32_t app_base)
{
    const uint32_t sp = ((const uint32_t *)app_base)[0];
    const uint32_t pc = ((const uint32_t *)app_base)[1];

    SysTick->CTRL = 0;                  /* açılışın başında zaten kapalı; güvence */
    for (uint32_t i = 0; i < 8U; i++) {
        NVIC->ICER[i] = 0xFFFFFFFFUL;
        NVIC->ICPR[i] = 0xFFFFFFFFUL;
    }
    SCB->VTOR = app_base;
    __DSB();
    __ISB();
    __set_MSP(sp);
    ((void (*)(void))pc)();
    for (;;) { }
}

/* ======================================================================== */
/*  RNG, RTC, sensörler                                                       */
/* ======================================================================== */

/** @brief Donanım RNG. */
uint32_t port_rng_u32(void)
{
    return rng_u32();
}

/** @brief RTC'yi LSE ile başlatır; takvim zaten ayarlıysa dokunmaz. */
bool port_rtc_init(void)
{
    RCC_PeriphCLKInitTypeDef pclk = {0};

    if (!__HAL_RCC_GET_FLAG(RCC_FLAG_LSERDY)) {
        return false;
    }
    HAL_PWR_EnableBkUpAccess();
    pclk.PeriphClockSelection = RCC_PERIPHCLK_RTC;
    pclk.RTCClockSelection    = RCC_RTCCLKSOURCE_LSE;
    if (HAL_RCCEx_PeriphCLKConfig(&pclk) != HAL_OK) {
        return false;
    }
    __HAL_RCC_RTC_ENABLE();
    s_rtc.Instance            = RTC;
    s_rtc.Init.HourFormat     = RTC_HOURFORMAT_24;
    s_rtc.Init.AsynchPrediv   = 127;
    s_rtc.Init.SynchPrediv    = 255;
    s_rtc.Init.OutPut         = RTC_OUTPUT_DISABLE;
    s_rtc.Init.OutPutPolarity = RTC_OUTPUT_POLARITY_HIGH;
    s_rtc.Init.OutPutType     = RTC_OUTPUT_TYPE_OPENDRAIN;
    s_rtc.Init.OutPutRemap    = RTC_OUTPUT_REMAP_NONE;
    if ((RTC->ISR & RTC_ISR_INITS) != 0U) {
        s_rtc.State = HAL_RTC_STATE_READY;
        s_has_rtc = true;
    } else {
        s_has_rtc = (HAL_RTC_Init(&s_rtc) == HAL_OK);
    }
    return s_has_rtc;
}

/** @brief RTC'den UTC unix zamanı (GetTime + GetDate sırası zorunlu). */
uint32_t port_rtc_get(void)
{
    RTC_TimeTypeDef t;
    RTC_DateTypeDef d;
    civil_time_t c;

    if (!s_has_rtc) {
        return 0;
    }
    HAL_RTC_GetTime(&s_rtc, &t, RTC_FORMAT_BIN);
    HAL_RTC_GetDate(&s_rtc, &d, RTC_FORMAT_BIN);
    c.year  = (uint16_t)(2000U + d.Year);
    c.month = d.Month;
    c.day   = d.Date;
    c.hour  = t.Hours;
    c.min   = t.Minutes;
    c.sec   = t.Seconds;
    return civil_to_unix(&c);
}

/** @brief RTC'yi ayarlar. */
void port_rtc_set(uint32_t unix_time)
{
    civil_time_t c;
    RTC_TimeTypeDef t = {0};
    RTC_DateTypeDef d = {0};

    if (!s_has_rtc) {
        return;
    }
    unix_to_civil(unix_time, &c);
    t.Hours   = c.hour;
    t.Minutes = c.min;
    t.Seconds = c.sec;
    d.Year    = (uint8_t)(c.year - 2000U);
    d.Month   = c.month;
    d.Date    = c.day;
    d.WeekDay = c.wday;
    HAL_RTC_SetTime(&s_rtc, &t, RTC_FORMAT_BIN);
    HAL_RTC_SetDate(&s_rtc, &d, RTC_FORMAT_BIN);
}

/** @brief ADC3 ile çip sıcaklığı ve VDDA (ilk çağrıda ADC başlatılır). */
bool port_sensors_read(int32_t *temp_x10, uint32_t *vdda_mv)
{
    static bool inited;

    if (!inited) {
        inited = adc_sensors_init();
        if (!inited) {
            return false;
        }
    }
    return adc_sensors_read(temp_x10, vdda_mv);
}

/* ======================================================================== */
/*  Kart                                                                      */
/* ======================================================================== */

/** @brief LD1 yeşil (heartbeat), LD2 sarı (durum), LD3 kırmızı (hata). */
void port_led_set(port_led_t led, bool on)
{
    switch (led) {
    case PORT_LED_HEARTBEAT: LED1_PORT->BSRR = on ? LED1_PIN : ((uint32_t)LED1_PIN << 16); break;
    case PORT_LED_STATUS:    LED2_PORT->BSRR = on ? LED2_PIN : ((uint32_t)LED2_PIN << 16); break;
    case PORT_LED_ERROR:     LED3_PORT->BSRR = on ? LED3_PIN : ((uint32_t)LED3_PIN << 16); break;
    default: break;
    }
}

/** @brief B1 (aktif yüksek). */
bool port_button_pressed(void)
{
    return HAL_GPIO_ReadPin(BTN1_PORT, BTN1_PIN) == GPIO_PIN_SET;
}
