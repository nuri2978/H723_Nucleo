/**
 * @file    log.h
 * @brief   UART (ST-Link VCP) üzerinden zaman damgalı sistem logu.
 */
#ifndef LOG_H
#define LOG_H

#include <stdarg.h>
#include <stdint.h>

/** @brief USART3'ü 115200-8N1 olarak başlatır. Zamanlayıcıdan önce çağrılmalı. */
void log_init(void);

/**
 * @brief printf biçiminde, "[  12.345] " önekli tek satır log yazar.
 *        Task'lar arasında güvenlidir; ISR'dan çağrılmamalıdır.
 */
void log_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/** @brief Önek ve satır sonu eklemeden ham metin yazar (konsol için). */
void log_write_raw(const char *s, unsigned len);

/**
 * @brief UART'tan bir karakter okur (RX kesmesi + stream buffer).
 * @param timeout_ms Bekleme süresi
 * @return Karakter (0-255) veya zaman aşımında -1
 */
int log_getc(uint32_t timeout_ms);

#endif /* LOG_H */
