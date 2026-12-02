/**
 * @file    script_pins.h
 * @brief   Script'lerin ASLA kullanamayacağı (kilitli) pinler.
 *
 * Bu listedeki pinlere script'ler hiçbir şekilde erişemez: ne GPIO olarak
 * (pin_claim) ne de çevre birimi pini olarak (i2c_open, spi_open, uart_open,
 * pwm_start, adc_read, dac_write). Listede olmayan tüm pinler kullanılabilir.
 *
 * Satır biçimi: PIN_LOCK(port, pin)   port: A..H harfi
 * Bir pini kilitlemek için satır ekle, kilidi açmak için satırı sil ve
 * firmware'i yeniden derle.
 *
 * UYARI: Aşağıdaki varsayılan kilitler kartın çalışması için gereklidir.
 * Ethernet RMII pinleri kullanılmasa da kartta LAN8742 PHY'ye bağlıdır; PHY'nin
 * çıkışlarıyla çakışmasın diye kilitlidir. Konsol ve hata ayıklayıcı pinleri
 * açılırsa terminal ya da ST-Link bozulur.
 */
#ifndef SCRIPT_PINS_H
#define SCRIPT_PINS_H

#define SCRIPT_LOCKED_PINS                                                    \
    /* --- Ethernet RMII (kartta LAN8742 PHY'ye bağlı) ----------------- */  \
    PIN_LOCK(A, 1)   /* ETH_REF_CLK */                                       \
    PIN_LOCK(A, 2)   /* ETH_MDIO */                                          \
    PIN_LOCK(A, 7)   /* ETH_CRS_DV */                                        \
    PIN_LOCK(B, 13)  /* ETH_TXD1 */                                          \
    PIN_LOCK(C, 1)   /* ETH_MDC */                                           \
    PIN_LOCK(C, 4)   /* ETH_RXD0 */                                          \
    PIN_LOCK(C, 5)   /* ETH_RXD1 */                                          \
    PIN_LOCK(G, 11)  /* ETH_TX_EN */                                         \
    PIN_LOCK(G, 13)  /* ETH_TXD0 */                                          \
    /* --- ST-Link sanal COM portu (konsol, bootloader YMODEM) --------- */  \
    PIN_LOCK(D, 8)   /* USART3_TX */                                         \
    PIN_LOCK(D, 9)   /* USART3_RX */                                         \
    /* --- Hata ayıklama (SWD) ----------------------------------------- */  \
    PIN_LOCK(A, 13)  /* SWDIO */                                             \
    PIN_LOCK(A, 14)  /* SWCLK */                                             \
    PIN_LOCK(B, 3)   /* SWO */                                               \
    /* --- Saat kaynakları --------------------------------------------- */  \
    PIN_LOCK(H, 0)   /* HSE (ST-Link MCO 8 MHz) */                           \
    PIN_LOCK(H, 1)   /* HSE */                                               \
    PIN_LOCK(C, 14)  /* LSE 32.768 kHz (RTC) */                              \
    PIN_LOCK(C, 15)  /* LSE */                                               \
    /* --- USB OTG (kullanıcı USB konnektörü) -------------------------- */  \
    PIN_LOCK(A, 11)  /* USB_DM */                                            \
    PIN_LOCK(A, 12)  /* USB_DP */

#endif /* SCRIPT_PINS_H */
