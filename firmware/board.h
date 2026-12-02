/**
 * @file    board.h
 * @brief   NUCLEO-H723ZG (MB1364) kart pinleri ve sabitleri.
 */
#ifndef BOARD_H
#define BOARD_H

#include "stm32h7xx_hal.h"

/* --- Kullanıcı LED'leri / buton ---------------------------------------- */
#define LED1_PORT       GPIOB           /* LD1 yeşil  : heartbeat */
#define LED1_PIN        GPIO_PIN_0
#define LED2_PORT       GPIOE           /* LD2 sarı */
#define LED2_PIN        GPIO_PIN_1
#define LED3_PORT       GPIOB           /* LD3 kırmızı */
#define LED3_PIN        GPIO_PIN_14
#define BTN1_PORT       GPIOC           /* B1 (aktif yüksek) */
#define BTN1_PIN        GPIO_PIN_13

/* --- ST-Link VCP: USART3 (PD8 TX, PD9 RX) ------------------------------ */
#define CONSOLE_UART            USART3
#define CONSOLE_BAUD            115200U

/* --- Ethernet RMII (AF11) ----------------------------------------------
 * PA1 REF_CLK, PA2 MDIO, PA7 CRS_DV, PC1 MDC, PC4 RXD0, PC5 RXD1,
 * PB13 TXD1, PG11 TX_EN, PG13 TXD0 */
#define ETH_PHY_ADDRESS         0U

#endif /* BOARD_H */
