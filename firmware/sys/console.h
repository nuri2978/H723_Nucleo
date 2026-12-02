/**
 * @file    console.h
 * @brief   UART (ST-Link VCP) terminali: giriş + RBAC'lı komutlar.
 *
 * Web arayüzüyle aynı kullanıcı veritabanını ve rol yetkilerini kullanır.
 */
#ifndef CONSOLE_H
#define CONSOLE_H

#include <stdarg.h>

#include "auth/perm.h"

/** @brief Komut işleyici imzası. */
typedef void (*console_cmd_fn)(int argc, char **argv);

/** @brief Terminal komutu tanımı. */
typedef struct {
    const char     *name;
    perm_mask_t     perm;       /* 0 = oturum yeterli */
    const char     *usage;
    console_cmd_fn  fn;
} console_cmd_t;

/** @brief Console task'ını başlatır. */
void console_start_task(void);

/** @brief Terminale biçimli çıktı yazar ("\n" -> "\r\n"). */
void console_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/** @brief Oturum açmış terminal kullanıcısının adı ("" = yok). */
const char *console_user(void);

#endif /* CONSOLE_H */
