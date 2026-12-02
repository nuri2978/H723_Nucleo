/**
 * @file    console_cmds.h
 * @brief   Modüllerin terminale eklediği komutlar (script, ağ ayarı vb.).
 */
#ifndef CONSOLE_CMDS_H
#define CONSOLE_CMDS_H

#include <stddef.h>

#include "script/script_store.h"
#include "sys/console.h"
#include "util/app_err.h"

extern const console_cmd_t g_console_ext[];
extern const size_t        g_console_ext_count;

/** @brief Script'in açıklama/autorun bilgisini kodu değiştirmeden kaydeder. */
app_err_t console_script_resave(const script_meta_t *m, const char *desc, bool autorun);

#endif /* CONSOLE_CMDS_H */
