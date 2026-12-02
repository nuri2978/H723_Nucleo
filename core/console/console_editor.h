/**
 * @file    console_editor.h
 * @brief   Terminalde tam ekran Lua script editörü (BIOS menüsünden açılır).
 *
 * Tuşlar: oklar, Home/End, PgUp/PgDn, Backspace/Del, Enter (otomatik girinti),
 * Tab (4 boşluk), Ctrl+S kaydet (+ sözdizimi kontrolü), Ctrl+R kaydet ve
 * çalıştır, Ctrl+K satır sil, Ctrl+G satıra git, Ctrl+L ekranı yenile,
 * Esc/Ctrl+X çık.
 */
#ifndef CONSOLE_EDITOR_H
#define CONSOLE_EDITOR_H

#include <stdbool.h>

#include "script/script_store.h"

/**
 * @brief Editörü açar; kullanıcı çıkana kadar döner.
 * @param meta   Düzenlenecek script (is_new ise yalnızca name dolu olmalı)
 * @param is_new true: yeni script (ilk kayıtta oluşturulur)
 */
void editor_run(const script_meta_t *meta, bool is_new);

#endif /* CONSOLE_EDITOR_H */
