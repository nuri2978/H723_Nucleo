/**
 * @file    periph.h
 * @brief   Script'lerin kullandığı çevre birimleri: ADC, DAC, PWM, I2C, SPI, UART.
 *
 * Pinleri script seçer; sürücü pinmap tablosundan uygun çevre birimini ve AF
 * numarasını bulur. Pinler pin yöneticisi üzerinden OWNER_SCRIPT olarak alınır;
 * kilitli pinler (config/script_pins.h) reddedilir. Script bittiğinde
 * periph_release_all() tüm çevre birimlerini kapatır.
 *
 * Bu başlık HAL'e bağlı değildir (Lua bağlamaları PC'de test edilebilir).
 */
#ifndef PERIPH_H
#define PERIPH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PERIPH_PIN_NONE   0xFFU     /* isteğe bağlı pin verilmedi (ör. SPI MISO) */
#define PERIPH_XFER_MAX   256U      /* tek çağrıda en fazla aktarılacak bayt */

/** @brief Pin referansı. */
typedef struct {
    uint8_t port;   /* 0 = A ... 7 = H, PERIPH_PIN_NONE = yok */
    uint8_t pin;
} pin_ref_t;

/** @brief Sonuç kodları. */
typedef enum {
    PERIPH_OK = 0,
    PERIPH_ERR_LOCKED,      /* pin kilitli */
    PERIPH_ERR_BUSY,        /* pin ya da çevre birimi başka bir yerde kullanımda */
    PERIPH_ERR_NOFUNC,      /* pinde istenen fonksiyon yok */
    PERIPH_ERR_MISMATCH,    /* pinler aynı çevre birimine bağlanamıyor */
    PERIPH_ERR_ARG,         /* geçersiz argüman */
    PERIPH_ERR_NACK,        /* I2C cihazı cevap vermedi */
    PERIPH_ERR_TIMEOUT,
    PERIPH_ERR_HW,          /* HAL/donanım hatası */
    PERIPH_ERR_CLOSED       /* veri yolu kapalı */
} periph_err_t;

/** @brief Hata kodunun Türkçe açıklaması. */
const char *periph_err_str(periph_err_t e);

/* --- ADC / DAC ------------------------------------------------------------ */

/** @brief Pinin ADC değeri (12 bit, 0..4095). ADC1 > ADC2 > ADC3 tercih edilir. */
periph_err_t periph_adc_read(pin_ref_t p, uint16_t *raw12);

/** @brief Ölçülen VDDA (mV); ADC/DAC ölçeklemesi için. */
uint32_t periph_vdda_mv(void);

/** @brief DAC çıkışı (12 bit). Yalnızca PA4 (OUT1) ve PA5 (OUT2). */
periph_err_t periph_dac_write(pin_ref_t p, uint16_t value12);

/* --- PWM ------------------------------------------------------------------ */

/**
 * @brief PWM başlatır/günceller. Aynı timer'daki kanallar frekansı paylaşır.
 * @param duty_x10 Doluluk, 0.1 % biriminde (0..1000)
 * @param[out] timer Kullanılan timer numarası (NULL olabilir)
 */
periph_err_t periph_pwm_start(pin_ref_t p, uint32_t freq_hz, uint32_t duty_x10, uint8_t *timer);

/** @brief Yalnızca doluluk oranını değiştirir. */
periph_err_t periph_pwm_duty(pin_ref_t p, uint32_t duty_x10);

/** @brief PWM'i durdurur ve pini bırakır. */
periph_err_t periph_pwm_stop(pin_ref_t p);

/* --- I2C ------------------------------------------------------------------ */

/**
 * @brief I2C master açar. Hız 100 kHz'e kadar standart, üstü 400 kHz.
 * @param[out] inst Açılan I2C numarası (1..5)
 * @param[out] khz  Gerçek hız
 */
periph_err_t periph_i2c_open(pin_ref_t scl, pin_ref_t sda, uint32_t khz, uint8_t *inst, uint32_t *actual_khz);
periph_err_t periph_i2c_write(uint8_t inst, uint8_t addr, const uint8_t *d, size_t n);
periph_err_t periph_i2c_read(uint8_t inst, uint8_t addr, uint8_t *d, size_t n);
/** @brief 8 bitlik register'dan okuma (yazma + tekrar başlatma + okuma). */
periph_err_t periph_i2c_read_reg(uint8_t inst, uint8_t addr, uint8_t reg, uint8_t *d, size_t n);
/** @brief 8 bitlik register'a yazma. */
periph_err_t periph_i2c_write_reg(uint8_t inst, uint8_t addr, uint8_t reg, const uint8_t *d, size_t n);
/** @brief Adreste cihaz var mı? */
bool periph_i2c_probe(uint8_t inst, uint8_t addr);
void periph_i2c_close(uint8_t inst);

/* --- SPI ------------------------------------------------------------------ */

/**
 * @brief SPI master açar. MISO ya da MOSI PERIPH_PIN_NONE olabilir.
 *        CS pini script tarafından GPIO olarak sürülür.
 * @param mode SPI modu 0..3 (CPOL/CPHA)
 * @param[out] inst Açılan SPI numarası (1..6)
 * @param[out] actual_hz Gerçek saat (istenenden büyük olmayan en yakın değer)
 */
periph_err_t periph_spi_open(pin_ref_t sck, pin_ref_t miso, pin_ref_t mosi, uint32_t hz, uint8_t mode,
                             uint8_t *inst, uint32_t *actual_hz);
/** @brief Tam çift yönlü aktarım; tx NULL ise 0xFF gönderilir, rx NULL ise alınan atılır. */
periph_err_t periph_spi_transfer(uint8_t inst, const uint8_t *tx, uint8_t *rx, size_t n);
void periph_spi_close(uint8_t inst);

/* --- UART ----------------------------------------------------------------- */

/**
 * @brief UART açar (8N1). TX ya da RX PERIPH_PIN_NONE olabilir.
 *        Gelen veri kesmeyle 512 baytlık halka buffer'a alınır.
 * @param[out] inst Açılan (US)ART numarası
 */
periph_err_t periph_uart_open(pin_ref_t tx, pin_ref_t rx, uint32_t baud, uint8_t *inst);
periph_err_t periph_uart_write(uint8_t inst, const uint8_t *d, size_t n);
/** @brief Buffer'dan en fazla max bayt alır (beklemez). */
size_t periph_uart_read(uint8_t inst, uint8_t *d, size_t max);
/** @brief Buffer'da bekleyen bayt sayısı. */
size_t periph_uart_available(uint8_t inst);
void periph_uart_close(uint8_t inst);

/* --- Genel ---------------------------------------------------------------- */

/** @brief Script bitince: tüm çevre birimlerini kapatır, PWM'leri durdurur. */
void periph_release_all(void);

#endif /* PERIPH_H */
