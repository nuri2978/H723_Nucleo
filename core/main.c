/**
 * @file    main.c
 * @brief   Bootloader giriş noktası.
 *
 * Açılış sırası:
 *   1. Reset'ten hemen sonra "uygulamaya atla" isteği varsa (çevre birimlerine
 *      dokunmadan) uygulamaya geçilir.
 *   2. Aksi halde bootloader açılır: saat, konsol, depolama, kullanıcılar,
 *      Lua script motoru ve konsol/menü.
 *   3. Konsol 30 sn içinde giriş olmazsa uygulamayı başlatır (bkz. console.c).
 *
 * Autorun: flash'ta geçerli bir uygulama YOKSA autorun işaretli script açılışta
 * çalıştırılır (kart yalnızca bootloader + script ile çalışabilir). Uygulama
 * yüklüyse autorun devre dışıdır; açılış uygulamaya bırakılır.
 */
#include <stdbool.h>

#include "FreeRTOS.h"
#include "task.h"

#include "port.h"
#include "auth/user_db.h"
#include "boot/app_slot.h"
#include "console/console.h"
#include "cortexm/crash.h"
#include "gpio/pin_manager.h"
#include "script/script_host.h"
#include "script/script_log.h"
#include "script/script_store.h"
#include "sys/clock.h"
#include "sys/factory_reset.h"
#include "sys/heartbeat.h"
#include "sys/log.h"
#include "sys/monitor.h"
#include "sys/storage.h"

static bool s_factory_reset;
static bool s_stay;                     /* uygulama "bootloader'da kal" istedi */

/**
 * @brief Zamanlayıcı gerektiren servisleri başlatan tek seferlik task.
 */
static void app_init_task(void *arg)
{
    (void)arg;
    if (storage_init()) {
        storage_start_task();
    }
    if (s_factory_reset) {
        factory_reset_apply();
    }
    userdb_init();
    script_store_init();
    script_engine_init();
    console_start_task(s_stay || s_factory_reset);
    userdb_benchmark();
    if (app_slot_check(NULL) == APP_VALID) {
        log_printf("script: uygulama yüklü, autorun devre dışı");
    } else if (crash_previous() != NULL) {
        log_printf("script: önceki açılış hatayla bittiği için autorun atlandı");
    } else {
        script_engine_autorun();
    }
    log_printf("init: hazır");
    vTaskDelete(NULL);
}

/**
 * @brief Bootloader giriş noktası.
 */
int main(void)
{
    port_early_init();
    s_stay = app_slot_early_boot();     /* atlama isteği varsa geri dönmez */

    port_init();
    log_init();
    (void)crash_report_boot();
    clock_init();
    s_factory_reset = factory_reset_requested();

    log_printf("Bootloader %s (%s), %s @ %lu MHz, reset: %s", FW_VERSION, FW_BUILD_DATE, PORT_MCU_NAME,
               (unsigned long)(port_cpu_hz() / 1000000UL), monitor_reset_cause());

    pm_init();
    script_log_init();
    heartbeat_start_task();
    monitor_start_task();
    xTaskCreate(app_init_task, "AppInit", 1280, NULL, 4, NULL);

    vTaskStartScheduler();
    for (;;) { }
}
