/**
 * @file    main.c
 * @brief   Örnek uygulama (NUCLEO-H723ZG): bootloader'ın arkasına yüklenen ayrı
 *          firmware. HAL/RTOS kullanmaz; yalnızca CMSIS register'ları.
 *
 *   - LD1 (yeşil) 2 Hz yanıp söner.
 *   - USART3 (ST-Link VCP, 115200 8N1) üzerinden açılış mesajı yazar.
 *   - 'b' tuşu: bootloader'a "menüde kal" isteğiyle döner (geri sayım yapılmaz).
 *   - Diğer tuşlar: çalışma süresini yazar.
 *
 * Kendi uygulamanızda gereken tek şey: 0x400 ofsetindeki app_header_t
 * (aşağıdaki g_app_header + app.ld) ve imzalama (tools/app_image.py sign).
 */
#include <stdint.h>

#include "stm32h7xx.h"
#include "boot/app_header.h"

#define APP_VERSION   "blinky-1.0"
#define HSI_HZ        64000000UL        /* reset sonrası saat (bootloader saati değiştirmeden atlar) */
#define BAUD          115200UL

/* Bootloader'ın doğruladığı başlık; boyut/CRC'yi imzalama aracı yazar. */
__attribute__((section(".app_header"), used))
const app_header_t g_app_header = {
    .magic   = APP_HEADER_MAGIC,
    .flags   = APP_HDR_FLAG_NO_CRC,     /* imzalanınca temizlenir */
    .size    = 0,
    .crc32   = 0,
    .version = APP_VERSION,
};

static volatile uint32_t s_ms;

/** @brief 1 ms SysTick kesmesi. */
void SysTick_Handler(void)
{
    s_ms++;
}

/** @brief USART3'e metin yazar ('\n' -> CRLF). */
static void uart_puts(const char *s)
{
    for (; *s != '\0'; s++) {
        if (*s == '\n') {
            while ((USART3->ISR & USART_ISR_TXE_TXFNF) == 0U) { }
            USART3->TDR = '\r';
        }
        while ((USART3->ISR & USART_ISR_TXE_TXFNF) == 0U) { }
        USART3->TDR = (uint8_t)*s;
    }
    while ((USART3->ISR & USART_ISR_TC) == 0U) { }
}

/** @brief İşaretsiz sayıyı yazar. */
static void uart_putu(uint32_t v)
{
    char buf[11];
    int i = 10;

    buf[i] = '\0';
    do {
        buf[--i] = (char)('0' + v % 10U);
        v /= 10U;
    } while (v != 0U && i > 0);
    uart_puts(&buf[i]);
}

/** @brief LED pinleri ve USART3 (PD8 TX, PD9 RX, AF7). */
static void board_init(void)
{
    RCC->AHB4ENR |= RCC_AHB4ENR_GPIOBEN | RCC_AHB4ENR_GPIODEN;
    RCC->APB1LENR |= RCC_APB1LENR_USART3EN;
    (void)RCC->APB1LENR;

    /* PB0 (LD1) çıkış */
    GPIOB->MODER = (GPIOB->MODER & ~(3UL << (0 * 2))) | (1UL << (0 * 2));

    /* PD8/PD9 alternatif fonksiyon 7 */
    GPIOD->MODER = (GPIOD->MODER & ~((3UL << (8 * 2)) | (3UL << (9 * 2)))) | (2UL << (8 * 2)) | (2UL << (9 * 2));
    GPIOD->AFR[1] = (GPIOD->AFR[1] & ~0xFFUL) | 0x77UL;

    USART3->CR1 = 0;
    USART3->BRR = (HSI_HZ + BAUD / 2U) / BAUD;
    USART3->CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_UE;

    SysTick_Config(HSI_HZ / 1000U);
}

/** @brief Bootloader'a "menüde kal" isteğiyle döner. */
static void back_to_bootloader(void)
{
    uart_puts("\nBootloader'a dönülüyor...\n");
    BOOT_FLAG->req = BOOT_REQ_STAY;
    BOOT_FLAG->req_inv = ~BOOT_REQ_STAY;
    __DSB();
    NVIC_SystemReset();
}

/** @brief Uygulama giriş noktası. */
int main(void)
{
    uint32_t next = 0;

    SCB->VTOR = PORT_APP_BASE;          /* bootloader da ayarlar; debugger ile yüklemede gerekli */
    board_init();
    uart_puts("\n=== Örnek uygulama " APP_VERSION " çalışıyor ===\n"
              "LD1 yanıp sönüyor. 'b': bootloader menüsü, diğer tuşlar: çalışma süresi.\n");

    for (;;) {
        if ((int32_t)(s_ms - next) >= 0) {
            next += 250U;
            GPIOB->ODR ^= 1UL << 0;
        }
        if ((USART3->ISR & USART_ISR_RXNE_RXFNE) != 0U) {
            const char c = (char)USART3->RDR;
            if (c == 'b' || c == 'B') {
                back_to_bootloader();
            }
            uart_puts("Çalışma süresi: ");
            uart_putu(s_ms / 1000U);
            uart_puts(" sn\n");
        }
        if ((USART3->ISR & USART_ISR_ORE) != 0U) {
            USART3->ICR = USART_ICR_ORECF;
        }
    }
}
