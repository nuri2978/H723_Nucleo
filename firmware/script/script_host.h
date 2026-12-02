/**
 * @file    script_host.h
 * @brief   WAMR tabanlı script motoru: ScriptTask, host fonksiyonları, çalıştır/durdur.
 *
 * - Script'ler ayrı "ScriptTask" içinde (öncelik tskIDLE_PRIORITY+1, 16 KB stack) çalışır.
 * - Aynı anda tek script. Giriş noktası: export "run" () -> i32.
 * - Durdurma kooperatiftir: stop bayrağı her host çağrısında kontrol edilir ve
 *   "stopped" exception'ı ile script sonlandırılır (vTaskDelete yok).
 * - Script nasıl biterse bitsin pm_release_all(OWNER_SCRIPT) çağrılır.
 */
#ifndef SCRIPT_HOST_H
#define SCRIPT_HOST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "util/app_err.h"

/** @brief Çalışan script bilgisi. */
typedef struct {
    bool     running;
    int32_t  id;
    char     name[25];
    uint32_t elapsed_s;
} script_status_t;

/** @brief WAMR çalışma ortamını ve ScriptTask'ı başlatır. */
void script_engine_init(void);

/**
 * @brief Script'i çalıştırır. Başka bir script çalışıyorsa önce onu durdurur.
 *        Modül yüklenip örneklenene kadar bekler; hata varsa mesajla döner.
 */
app_err_t script_engine_run(int32_t id);

/** @brief Çalışan script'e durma isteği gönderir (beklemez). */
void script_engine_stop(void);

/** @brief Anlık durum. */
void script_engine_status(script_status_t *st);

/** @brief Autorun işaretli script'i başlatır (açılışta bir kez). */
void script_engine_autorun(void);

#endif /* SCRIPT_HOST_H */
