/**
 * @file    perm.c
 * @brief   Yetki adı ve açıklama tablosu.
 */
#include "auth/perm.h"

#include <string.h>

static const char *const k_names[PERM_COUNT] = {
    "dash", "script_view", "script_edit", "script_run", "users",
    "fw_update", "fw_start", "fw_erase", "monitor", "settings",
    "reboot", "factory", "cli"
};

static const char *const k_desc[PERM_COUNT] = {
    "Sistem bilgisi (Ana sekmesi)",
    "Script'leri görme",
    "Script yazma, yükleme, silme, autorun",
    "Script çalıştırma / durdurma",
    "Kullanıcı ve rol yönetimi",
    "Uygulama güncelleme (YMODEM)",
    "Uygulamayı başlatma",
    "Uygulamayı silme",
    "Görevler, günlük, pin haritası",
    "Tarih/saat, heartbeat LED",
    "Yeniden başlatma",
    "Fabrika ayarları",
    "Komut satırı (CLI)",
};

/** @brief İndeksten ad. */
const char *perm_name(unsigned i)
{
    return i < PERM_COUNT ? k_names[i] : "";
}

/** @brief İndeksten açıklama. */
const char *perm_desc(unsigned i)
{
    return i < PERM_COUNT ? k_desc[i] : "";
}

/** @brief Addan bit. */
perm_mask_t perm_from_name(const char *name)
{
    for (unsigned i = 0; i < PERM_COUNT; i++) {
        if (strcmp(name, k_names[i]) == 0) {
            return (perm_mask_t)(1U << i);
        }
    }
    return 0;
}
