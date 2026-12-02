/**
 * @file    platform_internal.h
 * @brief   WAMR için STM32H723 + FreeRTOS platform tanımları.
 *
 * Yalnızca vmcore API'si desteklenir (thread yöneticisi, WASI, soket yok).
 */
#ifndef _PLATFORM_INTERNAL_H
#define _PLATFORM_INTERNAL_H

#include <ctype.h>
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#ifndef BH_PLATFORM_H723
#define BH_PLATFORM_H723
#endif

#define BH_APPLET_PRESERVED_STACK_SIZE (2 * BH_KB)
#define BH_THREAD_DEFAULT_PRIORITY     1

typedef TaskHandle_t      korp_tid;
typedef TaskHandle_t      korp_thread;
typedef SemaphoreHandle_t korp_mutex;
typedef SemaphoreHandle_t korp_sem;
typedef SemaphoreHandle_t korp_rwlock;

/** @brief Koşul değişkeni (thread yöneticisi kapalı; yalnızca tip gerekli). */
typedef struct korp_cond {
    SemaphoreHandle_t sem;
} korp_cond;

typedef int   os_file_handle;
typedef void *os_dir_stream;
typedef int   os_raw_file_handle;

/** @brief Geçersiz dosya tanımlayıcısı. */
static inline os_file_handle os_get_invalid_handle(void)
{
    return -1;
}

/** @brief Sayfa boyutu (MMU yok; WAMR hizalama için kullanır). */
static inline int os_getpagesize(void)
{
    return 4096;
}

#endif /* _PLATFORM_INTERNAL_H */
