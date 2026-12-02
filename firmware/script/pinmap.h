/**
 * @file    pinmap.h
 * @brief   Pin -> çevre birimi fonksiyonu tablosu (tools/gen_pinmap.py üretir).
 *
 * Script'ler pinleri serbestçe seçer; sürücü bu tablodan pinin hangi çevre
 * birimine (ör. I2C1, SPI2, TIM4 kanal 3) ve hangi AF numarasıyla bağlandığını bulur.
 */
#ifndef PINMAP_H
#define PINMAP_H

#include <stdbool.h>
#include <stdint.h>

/** @brief Pin fonksiyonları. */
typedef enum {
    PF_ADC = 0,     /* inst = ADC no, ch = kanal */
    PF_DAC,         /* inst = 1, ch = çıkış (1/2) */
    PF_PWM,         /* inst = TIM no, ch = kanal (1..4) */
    PF_I2C_SCL,     /* inst = I2C no */
    PF_I2C_SDA,
    PF_SPI_SCK,     /* inst = SPI no */
    PF_SPI_MISO,
    PF_SPI_MOSI,
    PF_UART_TX,     /* inst = (US)ART no */
    PF_UART_RX
} pin_func_t;

/** @brief Tablo satırı. */
typedef struct {
    uint8_t port;   /* 0 = A ... 7 = H */
    uint8_t pin;
    uint8_t func;   /* pin_func_t */
    uint8_t inst;
    uint8_t ch;
    uint8_t af;
} pinmap_entry_t;

/**
 * @brief Pinin istenen fonksiyonu destekleyip desteklemediğini arar.
 * @param inst 0 = herhangi bir örnek; aksi halde yalnızca o örnek (ör. aynı I2C)
 * @return Bulunan satır ya da NULL
 */
const pinmap_entry_t *pinmap_find(uint32_t port, uint32_t pin, pin_func_t func, uint8_t inst);

#endif /* PINMAP_H */
