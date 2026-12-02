/**
 * @file    log.h
 * @brief   Konsol UART.ı üzerinden zaman damgalı sistem logu ve konsol girişi.
 */
#ifndef LOG_H
#define LOG_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** @brief Konsol UART.ını başlatır. Zamanlayıcıdan önce çağrılmalı. */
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

/** @brief true iken log_printf satırları atılır (konsol ham çıktısı etkilenmez). */
void log_set_quiet(bool quiet);

/** @brief Sistem logu susturulmuş mu? */
bool log_is_quiet(void);

/**
 * @brief Log geçmişinde seq > *since olan ilk satırı verir (son 48 satır tutulur).
 * @return Satır bulunduysa true; *since ilerletilir
 */
bool log_history_next(uint32_t *since, char *out, size_t cap);

/** @brief Konsol giriş buffer'ında bekleyen bayt var mı? */
bool log_rx_pending(void);

/** @brief Konsol giriş buffer'ındaki bekleyen karakterleri atar. */
void log_rx_flush(void);

#endif /* LOG_H */
