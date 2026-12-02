/**
 * @file    perm.c
 * @brief   Yetki adı tablosu.
 */
#include "auth/perm.h"

#include <string.h>

static const char *const k_names[PERM_COUNT] = {
    "dash", "script_view", "script_edit", "script_run", "users", "firmware"
};

/** @brief İndeksten ad. */
const char *perm_name(unsigned i)
{
    return i < PERM_COUNT ? k_names[i] : "";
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
