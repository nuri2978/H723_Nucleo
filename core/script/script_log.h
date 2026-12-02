/**
 * @file    script_log.h
 * @brief   Web konsolu için sıra numaralı log halkası (~300 satır).
 */
#ifndef SCRIPT_LOG_H
#define SCRIPT_LOG_H

#include <stdbool.h>
#include <stdint.h>

#define SCRIPT_LOG_LINES    300
#define SCRIPT_LOG_TEXT_MAX 64

/** @brief Satır sınıfı: "" normal, "e" hata, "s" sistem. */
typedef enum {
    LOG_NORMAL = 0,
    LOG_ERROR,
    LOG_SYSTEM
} script_log_class_t;

/** @brief Tek log satırı. */
typedef struct {
    uint32_t seq;
    uint8_t  cls;
    char     text[SCRIPT_LOG_TEXT_MAX];
} script_log_line_t;

/** @brief Halkayı hazırlar. */
void script_log_init(void);

/** @brief Satır ekler (uzun metin kesilir). */
void script_log_add(script_log_class_t cls, const char *text);

/** @brief printf biçimli satır ekler. */
void script_log_printf(script_log_class_t cls, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

/**
 * @brief seq > since olan ilk satırı bulur ve kopyalar.
 * @param[in,out] since Bulunan satırın seq değerine ilerletilir
 * @return Satır bulunduysa true
 */
bool script_log_next(uint32_t *since, script_log_line_t *out);

/** @brief Son yazılan satırın sıra numarası. */
uint32_t script_log_seq(void);

/** @brief Sınıfın JSON'daki "c" değeri. */
const char *script_log_class_str(uint8_t cls);

#endif /* SCRIPT_LOG_H */
