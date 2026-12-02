/* Otomatik üretildi: tools/gen_pinmap.py (ST STM32_open_pin_data, STM32H723ZGTx). ELLE DÜZENLEMEYİN. */
#ifndef PINMAP_H723_H
#define PINMAP_H723_H

#include "script/pinmap.h"

static const pinmap_entry_t k_pinmap[] = {
    { 0,  0, PF_ADC     ,  1, 16,  0 }, /* PA0 ADC1_INP16 */
    { 0,  0, PF_PWM     ,  2,  1,  1 }, /* PA0 TIM2_CH1 */
    { 0,  0, PF_PWM     ,  5,  1,  2 }, /* PA0 TIM5_CH1 */
    { 0,  0, PF_UART_TX ,  4,  0,  8 }, /* PA0 UART4_TX */
    { 0,  1, PF_ADC     ,  1, 17,  0 }, /* PA1 ADC1_INP17 */
    { 0,  1, PF_PWM     ,  2,  2,  1 }, /* PA1 TIM2_CH2 */
    { 0,  1, PF_PWM     ,  5,  2,  2 }, /* PA1 TIM5_CH2 */
    { 0,  1, PF_UART_RX ,  4,  0,  8 }, /* PA1 UART4_RX */
    { 0,  2, PF_ADC     ,  1, 14,  0 }, /* PA2 ADC1_INP14 */
    { 0,  2, PF_ADC     ,  2, 14,  0 }, /* PA2 ADC2_INP14 */
    { 0,  2, PF_PWM     ,  2,  3,  1 }, /* PA2 TIM2_CH3 */
    { 0,  2, PF_PWM     ,  5,  3,  2 }, /* PA2 TIM5_CH3 */
    { 0,  2, PF_PWM     , 15,  1,  4 }, /* PA2 TIM15_CH1 */
    { 0,  2, PF_UART_TX ,  2,  0,  7 }, /* PA2 USART2_TX */
    { 0,  3, PF_ADC     ,  1, 15,  0 }, /* PA3 ADC1_INP15 */
    { 0,  3, PF_ADC     ,  2, 15,  0 }, /* PA3 ADC2_INP15 */
    { 0,  3, PF_PWM     ,  2,  4,  1 }, /* PA3 TIM2_CH4 */
    { 0,  3, PF_PWM     ,  5,  4,  2 }, /* PA3 TIM5_CH4 */
    { 0,  3, PF_PWM     , 15,  2,  4 }, /* PA3 TIM15_CH2 */
    { 0,  3, PF_UART_RX ,  2,  0,  7 }, /* PA3 USART2_RX */
    { 0,  4, PF_ADC     ,  1, 18,  0 }, /* PA4 ADC1_INP18 */
    { 0,  4, PF_ADC     ,  2, 18,  0 }, /* PA4 ADC2_INP18 */
    { 0,  4, PF_DAC     ,  1,  1,  0 }, /* PA4 DAC1_OUT1 */
    { 0,  5, PF_ADC     ,  1, 19,  0 }, /* PA5 ADC1_INP19 */
    { 0,  5, PF_ADC     ,  2, 19,  0 }, /* PA5 ADC2_INP19 */
    { 0,  5, PF_DAC     ,  1,  2,  0 }, /* PA5 DAC1_OUT2 */
    { 0,  5, PF_PWM     ,  2,  1,  1 }, /* PA5 TIM2_CH1 */
    { 0,  5, PF_SPI_SCK ,  1,  0,  5 }, /* PA5 SPI1_SCK */
    { 0,  5, PF_SPI_SCK ,  6,  0,  8 }, /* PA5 SPI6_SCK */
    { 0,  6, PF_ADC     ,  1,  3,  0 }, /* PA6 ADC1_INP3 */
    { 0,  6, PF_ADC     ,  2,  3,  0 }, /* PA6 ADC2_INP3 */
    { 0,  6, PF_PWM     ,  3,  1,  2 }, /* PA6 TIM3_CH1 */
    { 0,  6, PF_PWM     , 13,  1,  9 }, /* PA6 TIM13_CH1 */
    { 0,  6, PF_SPI_MISO,  1,  0,  5 }, /* PA6 SPI1_MISO */
    { 0,  6, PF_SPI_MISO,  6,  0,  8 }, /* PA6 SPI6_MISO */
    { 0,  7, PF_ADC     ,  1,  7,  0 }, /* PA7 ADC1_INP7 */
    { 0,  7, PF_ADC     ,  2,  7,  0 }, /* PA7 ADC2_INP7 */
    { 0,  7, PF_PWM     ,  3,  2,  2 }, /* PA7 TIM3_CH2 */
    { 0,  7, PF_PWM     , 14,  1,  9 }, /* PA7 TIM14_CH1 */
    { 0,  7, PF_SPI_MOSI,  1,  0,  5 }, /* PA7 SPI1_MOSI */
    { 0,  7, PF_SPI_MOSI,  6,  0,  8 }, /* PA7 SPI6_MOSI */
    { 0,  8, PF_I2C_SCL ,  3,  0,  4 }, /* PA8 I2C3_SCL */
    { 0,  8, PF_I2C_SCL ,  5,  0,  6 }, /* PA8 I2C5_SCL */
    { 0,  8, PF_PWM     ,  1,  1,  1 }, /* PA8 TIM1_CH1 */
    { 0,  8, PF_UART_RX ,  7,  0, 11 }, /* PA8 UART7_RX */
    { 0,  9, PF_PWM     ,  1,  2,  1 }, /* PA9 TIM1_CH2 */
    { 0,  9, PF_SPI_SCK ,  2,  0,  5 }, /* PA9 SPI2_SCK */
    { 0,  9, PF_UART_TX ,  1,  0,  7 }, /* PA9 USART1_TX */
    { 0, 10, PF_PWM     ,  1,  3,  1 }, /* PA10 TIM1_CH3 */
    { 0, 10, PF_UART_RX ,  1,  0,  7 }, /* PA10 USART1_RX */
    { 0, 11, PF_PWM     ,  1,  4,  1 }, /* PA11 TIM1_CH4 */
    { 0, 11, PF_UART_RX ,  4,  0,  6 }, /* PA11 UART4_RX */
    { 0, 12, PF_SPI_SCK ,  2,  0,  5 }, /* PA12 SPI2_SCK */
    { 0, 12, PF_UART_TX ,  4,  0,  6 }, /* PA12 UART4_TX */
    { 1,  0, PF_ADC     ,  1,  9,  0 }, /* PB0 ADC1_INP9 */
    { 1,  0, PF_ADC     ,  2,  9,  0 }, /* PB0 ADC2_INP9 */
    { 1,  0, PF_PWM     ,  3,  3,  2 }, /* PB0 TIM3_CH3 */
    { 1,  1, PF_ADC     ,  1,  5,  0 }, /* PB1 ADC1_INP5 */
    { 1,  1, PF_ADC     ,  2,  5,  0 }, /* PB1 ADC2_INP5 */
    { 1,  1, PF_PWM     ,  3,  4,  2 }, /* PB1 TIM3_CH4 */
    { 1,  2, PF_SPI_MOSI,  3,  0,  7 }, /* PB2 SPI3_MOSI */
    { 1,  5, PF_PWM     ,  3,  2,  2 }, /* PB5 TIM3_CH2 */
    { 1,  5, PF_SPI_MOSI,  1,  0,  5 }, /* PB5 SPI1_MOSI */
    { 1,  5, PF_SPI_MOSI,  3,  0,  7 }, /* PB5 SPI3_MOSI */
    { 1,  5, PF_SPI_MOSI,  6,  0,  8 }, /* PB5 SPI6_MOSI */
    { 1,  5, PF_UART_RX ,  5,  0, 14 }, /* PB5 UART5_RX */
    { 1,  6, PF_I2C_SCL ,  1,  0,  4 }, /* PB6 I2C1_SCL */
    { 1,  6, PF_I2C_SCL ,  4,  0,  6 }, /* PB6 I2C4_SCL */
    { 1,  6, PF_PWM     ,  4,  1,  2 }, /* PB6 TIM4_CH1 */
    { 1,  6, PF_UART_TX ,  1,  0,  7 }, /* PB6 USART1_TX */
    { 1,  6, PF_UART_TX ,  5,  0, 14 }, /* PB6 UART5_TX */
    { 1,  7, PF_I2C_SDA ,  1,  0,  4 }, /* PB7 I2C1_SDA */
    { 1,  7, PF_I2C_SDA ,  4,  0,  6 }, /* PB7 I2C4_SDA */
    { 1,  7, PF_PWM     ,  4,  2,  2 }, /* PB7 TIM4_CH2 */
    { 1,  7, PF_UART_RX ,  1,  0,  7 }, /* PB7 USART1_RX */
    { 1,  8, PF_I2C_SCL ,  1,  0,  4 }, /* PB8 I2C1_SCL */
    { 1,  8, PF_I2C_SCL ,  4,  0,  6 }, /* PB8 I2C4_SCL */
    { 1,  8, PF_PWM     ,  4,  3,  2 }, /* PB8 TIM4_CH3 */
    { 1,  8, PF_PWM     , 16,  1,  1 }, /* PB8 TIM16_CH1 */
    { 1,  8, PF_UART_RX ,  4,  0,  8 }, /* PB8 UART4_RX */
    { 1,  9, PF_I2C_SDA ,  1,  0,  4 }, /* PB9 I2C1_SDA */
    { 1,  9, PF_I2C_SDA ,  4,  0,  6 }, /* PB9 I2C4_SDA */
    { 1,  9, PF_PWM     ,  4,  4,  2 }, /* PB9 TIM4_CH4 */
    { 1,  9, PF_PWM     , 17,  1,  1 }, /* PB9 TIM17_CH1 */
    { 1,  9, PF_UART_TX ,  4,  0,  8 }, /* PB9 UART4_TX */
    { 1, 10, PF_I2C_SCL ,  2,  0,  4 }, /* PB10 I2C2_SCL */
    { 1, 10, PF_PWM     ,  2,  3,  1 }, /* PB10 TIM2_CH3 */
    { 1, 10, PF_SPI_SCK ,  2,  0,  5 }, /* PB10 SPI2_SCK */
    { 1, 11, PF_I2C_SDA ,  2,  0,  4 }, /* PB11 I2C2_SDA */
    { 1, 11, PF_PWM     ,  2,  4,  1 }, /* PB11 TIM2_CH4 */
    { 1, 12, PF_UART_RX ,  5,  0, 14 }, /* PB12 UART5_RX */
    { 1, 13, PF_SPI_SCK ,  2,  0,  5 }, /* PB13 SPI2_SCK */
    { 1, 13, PF_UART_TX ,  5,  0, 14 }, /* PB13 UART5_TX */
    { 1, 14, PF_PWM     , 12,  1,  2 }, /* PB14 TIM12_CH1 */
    { 1, 14, PF_SPI_MISO,  2,  0,  5 }, /* PB14 SPI2_MISO */
    { 1, 14, PF_UART_TX ,  1,  0,  4 }, /* PB14 USART1_TX */
    { 1, 15, PF_PWM     , 12,  2,  2 }, /* PB15 TIM12_CH2 */
    { 1, 15, PF_SPI_MOSI,  2,  0,  5 }, /* PB15 SPI2_MOSI */
    { 1, 15, PF_UART_RX ,  1,  0,  4 }, /* PB15 USART1_RX */
    { 2,  0, PF_ADC     ,  1, 10,  0 }, /* PC0 ADC1_INP10 */
    { 2,  0, PF_ADC     ,  2, 10,  0 }, /* PC0 ADC2_INP10 */
    { 2,  0, PF_ADC     ,  3, 10,  0 }, /* PC0 ADC3_INP10 */
    { 2,  1, PF_ADC     ,  1, 11,  0 }, /* PC1 ADC1_INP11 */
    { 2,  1, PF_ADC     ,  2, 11,  0 }, /* PC1 ADC2_INP11 */
    { 2,  1, PF_ADC     ,  3, 11,  0 }, /* PC1 ADC3_INP11 */
    { 2,  1, PF_SPI_MOSI,  2,  0,  5 }, /* PC1 SPI2_MOSI */
    { 2,  4, PF_ADC     ,  1,  4,  0 }, /* PC4 ADC1_INP4 */
    { 2,  4, PF_ADC     ,  2,  4,  0 }, /* PC4 ADC2_INP4 */
    { 2,  5, PF_ADC     ,  1,  8,  0 }, /* PC5 ADC1_INP8 */
    { 2,  5, PF_ADC     ,  2,  8,  0 }, /* PC5 ADC2_INP8 */
    { 2,  6, PF_PWM     ,  3,  1,  2 }, /* PC6 TIM3_CH1 */
    { 2,  6, PF_PWM     ,  8,  1,  3 }, /* PC6 TIM8_CH1 */
    { 2,  6, PF_UART_TX ,  6,  0,  7 }, /* PC6 USART6_TX */
    { 2,  7, PF_PWM     ,  3,  2,  2 }, /* PC7 TIM3_CH2 */
    { 2,  7, PF_PWM     ,  8,  2,  3 }, /* PC7 TIM8_CH2 */
    { 2,  7, PF_UART_RX ,  6,  0,  7 }, /* PC7 USART6_RX */
    { 2,  8, PF_PWM     ,  3,  3,  2 }, /* PC8 TIM3_CH3 */
    { 2,  8, PF_PWM     ,  8,  3,  3 }, /* PC8 TIM8_CH3 */
    { 2,  9, PF_I2C_SDA ,  3,  0,  4 }, /* PC9 I2C3_SDA */
    { 2,  9, PF_I2C_SDA ,  5,  0,  6 }, /* PC9 I2C5_SDA */
    { 2,  9, PF_PWM     ,  3,  4,  2 }, /* PC9 TIM3_CH4 */
    { 2,  9, PF_PWM     ,  8,  4,  3 }, /* PC9 TIM8_CH4 */
    { 2, 10, PF_I2C_SDA ,  5,  0,  4 }, /* PC10 I2C5_SDA */
    { 2, 10, PF_SPI_SCK ,  3,  0,  6 }, /* PC10 SPI3_SCK */
    { 2, 10, PF_UART_TX ,  4,  0,  8 }, /* PC10 UART4_TX */
    { 2, 11, PF_I2C_SCL ,  5,  0,  4 }, /* PC11 I2C5_SCL */
    { 2, 11, PF_SPI_MISO,  3,  0,  6 }, /* PC11 SPI3_MISO */
    { 2, 11, PF_UART_RX ,  4,  0,  8 }, /* PC11 UART4_RX */
    { 2, 12, PF_PWM     , 15,  1,  2 }, /* PC12 TIM15_CH1 */
    { 2, 12, PF_SPI_MOSI,  3,  0,  6 }, /* PC12 SPI3_MOSI */
    { 2, 12, PF_SPI_SCK ,  6,  0,  5 }, /* PC12 SPI6_SCK */
    { 2, 12, PF_UART_TX ,  5,  0,  8 }, /* PC12 UART5_TX */
    { 3,  0, PF_UART_RX ,  4,  0,  8 }, /* PD0 UART4_RX */
    { 3,  1, PF_UART_TX ,  4,  0,  8 }, /* PD1 UART4_TX */
    { 3,  2, PF_UART_RX ,  5,  0,  8 }, /* PD2 UART5_RX */
    { 3,  3, PF_SPI_SCK ,  2,  0,  5 }, /* PD3 SPI2_SCK */
    { 3,  5, PF_UART_TX ,  2,  0,  7 }, /* PD5 USART2_TX */
    { 3,  6, PF_SPI_MOSI,  3,  0,  5 }, /* PD6 SPI3_MOSI */
    { 3,  6, PF_UART_RX ,  2,  0,  7 }, /* PD6 USART2_RX */
    { 3,  7, PF_SPI_MOSI,  1,  0,  5 }, /* PD7 SPI1_MOSI */
    { 3, 12, PF_I2C_SCL ,  4,  0,  4 }, /* PD12 I2C4_SCL */
    { 3, 12, PF_PWM     ,  4,  1,  2 }, /* PD12 TIM4_CH1 */
    { 3, 13, PF_I2C_SDA ,  4,  0,  4 }, /* PD13 I2C4_SDA */
    { 3, 13, PF_PWM     ,  4,  2,  2 }, /* PD13 TIM4_CH2 */
    { 3, 14, PF_PWM     ,  4,  3,  2 }, /* PD14 TIM4_CH3 */
    { 3, 14, PF_UART_RX ,  9,  0, 11 }, /* PD14 UART9_RX */
    { 3, 15, PF_PWM     ,  4,  4,  2 }, /* PD15 TIM4_CH4 */
    { 3, 15, PF_UART_TX ,  9,  0, 11 }, /* PD15 UART9_TX */
    { 4,  0, PF_UART_RX ,  8,  0,  8 }, /* PE0 UART8_RX */
    { 4,  1, PF_UART_TX ,  8,  0,  8 }, /* PE1 UART8_TX */
    { 4,  2, PF_SPI_SCK ,  4,  0,  5 }, /* PE2 SPI4_SCK */
    { 4,  2, PF_UART_RX , 10,  0,  4 }, /* PE2 USART10_RX */
    { 4,  3, PF_UART_TX , 10,  0, 11 }, /* PE3 USART10_TX */
    { 4,  5, PF_PWM     , 15,  1,  4 }, /* PE5 TIM15_CH1 */
    { 4,  5, PF_SPI_MISO,  4,  0,  5 }, /* PE5 SPI4_MISO */
    { 4,  6, PF_PWM     , 15,  2,  4 }, /* PE6 TIM15_CH2 */
    { 4,  6, PF_SPI_MOSI,  4,  0,  5 }, /* PE6 SPI4_MOSI */
    { 4,  7, PF_UART_RX ,  7,  0,  7 }, /* PE7 UART7_RX */
    { 4,  8, PF_UART_TX ,  7,  0,  7 }, /* PE8 UART7_TX */
    { 4,  9, PF_PWM     ,  1,  1,  1 }, /* PE9 TIM1_CH1 */
    { 4, 11, PF_PWM     ,  1,  2,  1 }, /* PE11 TIM1_CH2 */
    { 4, 12, PF_SPI_SCK ,  4,  0,  5 }, /* PE12 SPI4_SCK */
    { 4, 13, PF_PWM     ,  1,  3,  1 }, /* PE13 TIM1_CH3 */
    { 4, 13, PF_SPI_MISO,  4,  0,  5 }, /* PE13 SPI4_MISO */
    { 4, 14, PF_PWM     ,  1,  4,  1 }, /* PE14 TIM1_CH4 */
    { 4, 14, PF_SPI_MOSI,  4,  0,  5 }, /* PE14 SPI4_MOSI */
    { 5,  0, PF_I2C_SDA ,  2,  0,  4 }, /* PF0 I2C2_SDA */
    { 5,  0, PF_I2C_SDA ,  5,  0,  6 }, /* PF0 I2C5_SDA */
    { 5,  0, PF_PWM     , 23,  1, 13 }, /* PF0 TIM23_CH1 */
    { 5,  1, PF_I2C_SCL ,  2,  0,  4 }, /* PF1 I2C2_SCL */
    { 5,  1, PF_I2C_SCL ,  5,  0,  6 }, /* PF1 I2C5_SCL */
    { 5,  1, PF_PWM     , 23,  2, 13 }, /* PF1 TIM23_CH2 */
    { 5,  2, PF_PWM     , 23,  3, 13 }, /* PF2 TIM23_CH3 */
    { 5,  3, PF_ADC     ,  3,  5,  0 }, /* PF3 ADC3_INP5 */
    { 5,  3, PF_PWM     , 23,  4, 13 }, /* PF3 TIM23_CH4 */
    { 5,  4, PF_ADC     ,  3,  9,  0 }, /* PF4 ADC3_INP9 */
    { 5,  5, PF_ADC     ,  3,  4,  0 }, /* PF5 ADC3_INP4 */
    { 5,  6, PF_ADC     ,  3,  8,  0 }, /* PF6 ADC3_INP8 */
    { 5,  6, PF_PWM     , 16,  1,  1 }, /* PF6 TIM16_CH1 */
    { 5,  6, PF_PWM     , 23,  1, 13 }, /* PF6 TIM23_CH1 */
    { 5,  6, PF_UART_RX ,  7,  0,  7 }, /* PF6 UART7_RX */
    { 5,  7, PF_ADC     ,  3,  3,  0 }, /* PF7 ADC3_INP3 */
    { 5,  7, PF_PWM     , 17,  1,  1 }, /* PF7 TIM17_CH1 */
    { 5,  7, PF_PWM     , 23,  2, 13 }, /* PF7 TIM23_CH2 */
    { 5,  7, PF_SPI_SCK ,  5,  0,  5 }, /* PF7 SPI5_SCK */
    { 5,  7, PF_UART_TX ,  7,  0,  7 }, /* PF7 UART7_TX */
    { 5,  8, PF_ADC     ,  3,  7,  0 }, /* PF8 ADC3_INP7 */
    { 5,  8, PF_PWM     , 13,  1,  9 }, /* PF8 TIM13_CH1 */
    { 5,  8, PF_PWM     , 23,  3, 13 }, /* PF8 TIM23_CH3 */
    { 5,  8, PF_SPI_MISO,  5,  0,  5 }, /* PF8 SPI5_MISO */
    { 5,  9, PF_ADC     ,  3,  2,  0 }, /* PF9 ADC3_INP2 */
    { 5,  9, PF_PWM     , 14,  1,  9 }, /* PF9 TIM14_CH1 */
    { 5,  9, PF_PWM     , 23,  4, 13 }, /* PF9 TIM23_CH4 */
    { 5,  9, PF_SPI_MOSI,  5,  0,  5 }, /* PF9 SPI5_MOSI */
    { 5, 10, PF_ADC     ,  3,  6,  0 }, /* PF10 ADC3_INP6 */
    { 5, 11, PF_ADC     ,  1,  2,  0 }, /* PF11 ADC1_INP2 */
    { 5, 11, PF_PWM     , 24,  1, 14 }, /* PF11 TIM24_CH1 */
    { 5, 11, PF_SPI_MOSI,  5,  0,  5 }, /* PF11 SPI5_MOSI */
    { 5, 12, PF_ADC     ,  1,  6,  0 }, /* PF12 ADC1_INP6 */
    { 5, 12, PF_PWM     , 24,  2, 14 }, /* PF12 TIM24_CH2 */
    { 5, 13, PF_ADC     ,  2,  2,  0 }, /* PF13 ADC2_INP2 */
    { 5, 13, PF_PWM     , 24,  3, 14 }, /* PF13 TIM24_CH3 */
    { 5, 14, PF_ADC     ,  2,  6,  0 }, /* PF14 ADC2_INP6 */
    { 5, 14, PF_I2C_SCL ,  4,  0,  4 }, /* PF14 I2C4_SCL */
    { 5, 14, PF_PWM     , 24,  4, 14 }, /* PF14 TIM24_CH4 */
    { 5, 15, PF_I2C_SDA ,  4,  0,  4 }, /* PF15 I2C4_SDA */
    { 6,  0, PF_UART_RX ,  9,  0, 11 }, /* PG0 UART9_RX */
    { 6,  1, PF_UART_TX ,  9,  0, 11 }, /* PG1 UART9_TX */
    { 6,  9, PF_SPI_MISO,  1,  0,  5 }, /* PG9 SPI1_MISO */
    { 6,  9, PF_UART_RX ,  6,  0,  7 }, /* PG9 USART6_RX */
    { 6, 11, PF_SPI_SCK ,  1,  0,  5 }, /* PG11 SPI1_SCK */
    { 6, 11, PF_UART_RX , 10,  0,  4 }, /* PG11 USART10_RX */
    { 6, 12, PF_PWM     , 23,  1, 13 }, /* PG12 TIM23_CH1 */
    { 6, 12, PF_SPI_MISO,  6,  0,  5 }, /* PG12 SPI6_MISO */
    { 6, 12, PF_UART_TX , 10,  0,  4 }, /* PG12 USART10_TX */
    { 6, 13, PF_PWM     , 23,  2, 13 }, /* PG13 TIM23_CH2 */
    { 6, 13, PF_SPI_SCK ,  6,  0,  5 }, /* PG13 SPI6_SCK */
    { 6, 14, PF_PWM     , 23,  3, 13 }, /* PG14 TIM23_CH3 */
    { 6, 14, PF_SPI_MOSI,  6,  0,  5 }, /* PG14 SPI6_MOSI */
    { 6, 14, PF_UART_TX ,  6,  0,  7 }, /* PG14 USART6_TX */
};

#define PINMAP_COUNT (sizeof k_pinmap / sizeof k_pinmap[0])

#endif /* PINMAP_H723_H */
