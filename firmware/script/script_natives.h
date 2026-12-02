/**
 * @file    script_natives.h
 * @brief   "env" modülü host fonksiyonları ve motor kancaları.
 *
 * İmzalar (WAMR):
 *   pin_claim (ii)i   pin_mode (iii)i   pin_write (iii)   pin_read (ii)i
 *   pin_release (ii)  delay_ms (i)      log_str ($)
 */
#ifndef SCRIPT_NATIVES_H
#define SCRIPT_NATIVES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "wasm_export.h"

extern NativeSymbol   g_script_natives[];
extern const uint32_t g_script_native_count;

#define SCRIPT_MAX_PAGES 1U      /* 64 KB linear memory */

/**
 * @brief Örneklenmiş modülün linear memory'sinin 1 sayfayı (64 KB) aşmadığını
 *        doğrular. WAMR'ın max_memory_pages parametresi yalnızca üst sınırı
 *        kırptığından başlangıç boyutu ayrıca kontrol edilir.
 * @return Uygunsa true; değilse err'e açıklama yazar
 */
bool script_check_memory(wasm_module_inst_t inst, char *err, size_t cap);

/** @brief Motor tarafından sağlanır: durdurma isteği var mı? */
bool script_stop_requested(void);

/** @brief Motor tarafından sağlanır: ScriptTask'ı ms kadar uyutur. */
void script_sleep_ms(uint32_t ms);

#endif /* SCRIPT_NATIVES_H */
