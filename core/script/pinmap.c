/**
 * @file    pinmap.c
 * @brief   Pin fonksiyon tablosunda arama.
 */
#include "script/pinmap.h"

#include <stddef.h>

#include "port.h"
#include PORT_PINMAP_HEADER

/**
 * @brief Pin/fonksiyon (ve isteğe bağlı örnek) eşleşmesini arar.
 */
const pinmap_entry_t *pinmap_find(uint32_t port, uint32_t pin, pin_func_t func, uint8_t inst)
{
    for (size_t i = 0; i < PINMAP_COUNT; i++) {
        const pinmap_entry_t *e = &k_pinmap[i];
        if (e->port == port && e->pin == pin && e->func == (uint8_t)func &&
            (inst == 0U || e->inst == inst)) {
            return e;
        }
    }
    return NULL;
}
