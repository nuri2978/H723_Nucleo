/**
 * @file    perm.h
 * @brief   Yetki anahtarları ve bit maskesi dönüşümleri.
 */
#ifndef PERM_H
#define PERM_H

#include <stdbool.h>
#include <stdint.h>

typedef uint8_t perm_mask_t;

/** @brief Yetki bitleri (index.html PERMS sırasıyla). */
enum {
    PERM_DASH        = 1U << 0,
    PERM_SCRIPT_VIEW = 1U << 1,
    PERM_SCRIPT_EDIT = 1U << 2,
    PERM_SCRIPT_RUN  = 1U << 3,
    PERM_USERS       = 1U << 4,
    PERM_FIRMWARE    = 1U << 5,      /* uygulama güncelle/başlat/sil */
};

#define PERM_COUNT  6U
#define PERM_ALL    ((perm_mask_t)((1U << PERM_COUNT) - 1U))

/** @brief i. yetkinin anahtar adı ("dash", "script_view", ...). */
const char *perm_name(unsigned i);

/**
 * @brief Anahtar adını bit'e çevirir.
 * @return Bilinmiyorsa 0
 */
perm_mask_t perm_from_name(const char *name);

#endif /* PERM_H */
