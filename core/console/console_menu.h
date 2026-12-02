/**
 * @file    console_menu.h
 * @brief   BIOS tarzı, sekmeli tam ekran terminal menüsü.
 *
 * Sekmeler: Ana (sistem bilgisi), Script'ler, Pinler, Kullanıcılar, Sistem, Çıkış.
 * ←/→ sekme, ↑/↓ seçim, Enter aç, Esc geri/çıkış.
 */
#ifndef CONSOLE_MENU_H
#define CONSOLE_MENU_H

/** @brief Menüden çıkış nedeni. */
typedef enum {
    MENU_EXIT_LOGOUT = 0,   /* oturum kapatıldı (ya da zaman aşımı) */
    MENU_EXIT_CLI           /* komut satırına geçildi */
} menu_exit_t;

/**
 * @brief Menüyü çalıştırır (oturum açık olmalı). Menü açıkken sistem logu
 *        ekrana yazılmaz, "Sistem > Sistem günlüğü"nde görülür.
 */
menu_exit_t console_menu_run(void);

#endif /* CONSOLE_MENU_H */
