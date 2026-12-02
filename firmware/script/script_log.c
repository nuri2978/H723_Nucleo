/**
 * @file    script_log.c
 * @brief   Log halkası. DTCM'de durur (AXI SRAM WAMR havuzuna ayrıldı).
 */
#include "script/script_log.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"

static script_log_line_t s_lines[SCRIPT_LOG_LINES] __attribute__((section(".dtcm_bss")));
static uint32_t          s_seq;            /* son yazılan satırın numarası */
static SemaphoreHandle_t s_mutex;

/** @brief Mutex'i oluşturur. */
void script_log_init(void)
{
    s_mutex = xSemaphoreCreateMutex();
}

/** @brief Satırı halkaya yazar (en eskiyi ezer). */
void script_log_add(script_log_class_t cls, const char *text)
{
    script_log_line_t *l;

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    s_seq++;
    l = &s_lines[s_seq % SCRIPT_LOG_LINES];
    l->seq = s_seq;
    l->cls = (uint8_t)cls;
    strncpy(l->text, text, sizeof l->text - 1U);
    l->text[sizeof l->text - 1U] = '\0';
    xSemaphoreGive(s_mutex);
}

/** @brief Biçimli satır ekler. */
void script_log_printf(script_log_class_t cls, const char *fmt, ...)
{
    char buf[SCRIPT_LOG_TEXT_MAX];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    script_log_add(cls, buf);
}

/** @brief since'den sonraki ilk satırı verir. */
bool script_log_next(uint32_t *since, script_log_line_t *out)
{
    bool ok = false;

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (*since < s_seq) {
        uint32_t want = *since + 1U;
        const uint32_t oldest = (s_seq >= SCRIPT_LOG_LINES) ? s_seq - SCRIPT_LOG_LINES + 1U : 1U;

        if (want < oldest) {
            want = oldest;          /* istemci çok geride kaldı */
        }
        *out = s_lines[want % SCRIPT_LOG_LINES];
        *since = want;
        ok = true;
    }
    xSemaphoreGive(s_mutex);
    return ok;
}

/** @brief "c" alanı değeri. */
const char *script_log_class_str(uint8_t cls)
{
    switch (cls) {
    case LOG_ERROR:  return "e";
    case LOG_SYSTEM: return "s";
    default:         return "";
    }
}
