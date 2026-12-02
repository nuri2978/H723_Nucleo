/**
 * @file    script_host.h
 * @brief   Lua script motoru: ScriptTask, çalıştır/durdur, autorun.
 *
 * - Web editörüne yazılan Lua kodu kartta doğrudan derlenip çalıştırılır.
 * - Script'ler ayrı "ScriptTask" içinde (öncelik tskIDLE_PRIORITY+1) çalışır;
 *   aynı anda tek script. Lua belleği 96 KB ile sınırlıdır.
 * - Durdurma: bayrak her API çağrısında ve her 1000 VM komutunda kontrol edilir,
 *   sonsuz döngüler de durdurulur (vTaskDelete yok).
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

/** @brief ScriptTask'ı başlatır. */
void script_engine_init(void);

/**
 * @brief Script'i çalıştırır. Başka bir script çalışıyorsa önce onu durdurur.
 *        Kod derlenene kadar bekler; sözdizimi hatası varsa mesajla döner.
 */
app_err_t script_engine_run(int32_t id);

/** @brief Çalışan script'e durma isteği gönderir (beklemez). */
void script_engine_stop(void);

/** @brief Anlık durum. */
void script_engine_status(script_status_t *st);

/**
 * @brief Autorun işaretli script'i başlatır (açılışta bir kez). Yalnızca
 *        flash'ta geçerli bir uygulama yokken çağrılır (bkz. main.c).
 */
void script_engine_autorun(void);

#endif /* SCRIPT_HOST_H */
