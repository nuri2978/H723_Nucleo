/**
 * @file    perm.h
 * @brief   Yetki anahtarları ve bit maskesi dönüşümleri.
 *
 * Her yetki menüde bir sekmeyi ya da öğeyi açar; yetkisi olmayan kullanıcı o
 * sekmeyi/öğeyi hiç görmez. CLI komutları da aynı yetkilerle denetlenir.
 * admin rolü her zaman tüm yetkilere sahiptir.
 */
#ifndef PERM_H
#define PERM_H

#include <stdbool.h>
#include <stdint.h>

typedef uint16_t perm_mask_t;

/** @brief Yetki bitleri (kayıtta adlarıyla saklanır; sıra değişebilir). */
enum {
    PERM_DASH        = 1U << 0,     /* Ana sekmesi: sistem bilgisi */
    PERM_SCRIPT_VIEW = 1U << 1,     /* script listesi ve kodu görme */
    PERM_SCRIPT_EDIT = 1U << 2,     /* script yazma, yükleme, silme, autorun */
    PERM_SCRIPT_RUN  = 1U << 3,     /* script çalıştırma / durdurma */
    PERM_USERS       = 1U << 4,     /* kullanıcı ve rol yönetimi */
    PERM_FW_UPDATE   = 1U << 5,     /* uygulamayı YMODEM ile güncelleme */
    PERM_FW_START    = 1U << 6,     /* uygulamayı elle başlatma */
    PERM_FW_ERASE    = 1U << 7,     /* uygulamayı silme */
    PERM_MONITOR     = 1U << 8,     /* Görevler, Günlük, Pinler sekmeleri */
    PERM_SETTINGS    = 1U << 9,     /* tarih/saat, heartbeat LED */
    PERM_REBOOT      = 1U << 10,    /* yeniden başlatma */
    PERM_FACTORY     = 1U << 11,    /* fabrika ayarları */
    PERM_CLI         = 1U << 12,    /* komut satırına geçiş */
};

#define PERM_COUNT  13U
#define PERM_ALL    ((perm_mask_t)((1U << PERM_COUNT) - 1U))
#define PERM_FW_ANY (PERM_FW_UPDATE | PERM_FW_START | PERM_FW_ERASE)
#define PERM_SCRIPT_ANY (PERM_SCRIPT_VIEW | PERM_SCRIPT_EDIT | PERM_SCRIPT_RUN)

/** @brief i. yetkinin anahtar adı ("dash", "script_view", ...). */
const char *perm_name(unsigned i);

/** @brief i. yetkinin Türkçe açıklaması (menüdeki işaretli liste). */
const char *perm_desc(unsigned i);

/**
 * @brief Anahtar adını bit'e çevirir.
 * @return Bilinmiyorsa 0
 */
perm_mask_t perm_from_name(const char *name);

#endif /* PERM_H */
