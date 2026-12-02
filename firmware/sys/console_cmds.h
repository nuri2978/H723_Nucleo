/**
 * @file    console_cmds.h
 * @brief   Modüllerin terminale eklediği komutlar (script, ağ ayarı vb.).
 */
#ifndef CONSOLE_CMDS_H
#define CONSOLE_CMDS_H

#include <stddef.h>

#include "sys/console.h"

extern const console_cmd_t g_console_ext[];
extern const size_t        g_console_ext_count;

#endif /* CONSOLE_CMDS_H */
