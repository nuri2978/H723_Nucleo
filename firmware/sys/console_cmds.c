/**
 * @file    console_cmds.c
 * @brief   Ek terminal komutları: script yönetimi.
 */
#include "sys/console_cmds.h"

#include <stdlib.h>
#include <string.h>

#include "auth/perm.h"
#include "script/script_host.h"
#include "script/script_store.h"

/**
 * @brief Argümanı id ya da script adı olarak çözer.
 */
static bool resolve_script(const char *arg, int32_t *id)
{
    char *end;
    long v = strtol(arg, &end, 10);

    if (*end == '\0' && v > 0) {
        *id = (int32_t)v;
        return true;
    }
    return script_store_find_by_name(arg, id);
}

/** @brief script list: kayıtlı script'ler. */
static void script_list(void)
{
    script_meta_t list[SCRIPT_MAX_COUNT];
    script_status_t st;
    const size_t n = script_store_list(list, SCRIPT_MAX_COUNT);

    script_engine_status(&st);
    for (size_t i = 0; i < n; i++) {
        console_printf("%3ld  %-24s %-5s %6lu B %s%s\n", (long)list[i].id, list[i].name,
                       list[i].bin_type ? script_bin_name(list[i].bin_type) : "-",
                       (unsigned long)list[i].bin_size, list[i].autorun ? "[autorun]" : "",
                       (st.running && st.id == list[i].id) ? " [çalışıyor]" : "");
    }
    if (n == 0U) {
        console_printf("Kayıtlı script yok\n");
    }
}

/**
 * @brief script list | run <id|ad> | stop | status
 */
static void cmd_script(int argc, char **argv)
{
    script_status_t st;
    int32_t id;

    if (argc >= 2 && strcmp(argv[1], "list") == 0) {
        script_list();
    } else if (argc == 3 && strcmp(argv[1], "run") == 0) {
        if (!resolve_script(argv[2], &id)) {
            console_printf("Script bulunamadı\n");
            return;
        }
        app_err_t err = script_engine_run(id);
        console_printf("%s\n", app_ok(err) ? "Başlatıldı" : err.msg);
    } else if (argc == 2 && strcmp(argv[1], "stop") == 0) {
        script_engine_stop();
        console_printf("Durdurma isteği gönderildi\n");
    } else if (argc == 2 && strcmp(argv[1], "status") == 0) {
        script_engine_status(&st);
        if (st.running) {
            console_printf("Çalışıyor: #%ld %s (%lu sn)\n", (long)st.id, st.name, (unsigned long)st.elapsed_s);
        } else {
            console_printf("Boşta\n");
        }
    } else {
        console_printf("Kullanım: script list | run <id|ad> | stop | status\n");
    }
}

const console_cmd_t g_console_ext[] = {
    { "script", PERM_SCRIPT_VIEW, "script list|run <id|ad>|stop|status", cmd_script },
};

const size_t g_console_ext_count = sizeof g_console_ext / sizeof g_console_ext[0];
