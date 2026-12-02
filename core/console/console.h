/**
 * @file    console.h
 * @brief   UART (ST-Link VCP) terminali: giriş + RBAC'lı komutlar.
 *
 * Kullanıcı veritabanı ve rol yetkileri menüyle ortaktır.
 */
#ifndef CONSOLE_H
#define CONSOLE_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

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

/**
 * @brief Console task'ını başlatır.
 * @param stay true: açılış geri sayımı yapılmaz, bootloader'da kalınır
 */
void console_start_task(bool stay);

/** @brief Terminale biçimli çıktı yazar ("\n" -> "\r\n"). */
void console_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/** @brief Oturum açmış terminal kullanıcısının adı ("" = yok). */
const char *console_user(void);

/**
 * @brief Terminalden bir satır okur (yankı, backspace, Ctrl+C).
 * @param hidden true ise karakterler yerine '*' basılır (şifre)
 * @return Satır uzunluğu; zaman aşımında -1
 */
int console_read_line(char *buf, size_t cap, bool hidden, uint32_t timeout_ms);

/** @brief Oturum açmış kullanıcının rolü ("" = yok). */
const char *console_role(void);

/** @brief Oturumun yetki maskesi. */
perm_mask_t console_perms(void);

/** @brief Oturumu kapatır. */
void console_logout(void);

/** @brief Bir terminal komutunu (yetki denetimiyle) çalıştırır, ör. "script run 3". */
void console_exec(const char *cmdline);

/** @brief Oturumun yetkisi var mı? Yoksa "Yetki yok" yazar. */
bool console_require(perm_mask_t perm);

/** @brief Uygulama alanını siler, sonucu loglar ve yazar (yetki/onay çağıranda). */
void console_app_erase(void);

#endif /* CONSOLE_H */
