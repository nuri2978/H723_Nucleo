/**
 * @file    script_log.c
 * @brief   Log halkası. DTCM'de durur (AXI SRAM ağ ve Lua heap'ine ayrıldı).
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

/**
 * @brief UTF-8 karakteri bölmeden, en fazla max bayt olacak kesme noktası.
 */
static size_t utf8_cut(const char *s, size_t len, size_t max)
{
    size_t n = len < max ? len : max;

    const size_t limit = n;

    while (n > 0U && n < len && ((unsigned char)s[n] & 0xC0U) == 0x80U) {
        n--;                            /* devam baytının ortasından bölme */
    }
    return (n > 0U) ? n : limit;        /* geçersiz UTF-8: yine de ilerle */
}

/**
 * @brief Metni halkaya yazar (en eskiyi ezer). Uzun metin ve '\n' içeren metin
 *        birden fazla satıra bölünür.
 */
void script_log_add(script_log_class_t cls, const char *text)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    do {
        const char *nl = strchr(text, '\n');
        const size_t len = nl != NULL ? (size_t)(nl - text) : strlen(text);
        const size_t n = utf8_cut(text, len, SCRIPT_LOG_TEXT_MAX - 1U);
        script_log_line_t *l;

        s_seq++;
        l = &s_lines[s_seq % SCRIPT_LOG_LINES];
        l->seq = s_seq;
        l->cls = (uint8_t)cls;
        memcpy(l->text, text, n);
        l->text[n] = '\0';
        text += n;
        if (n == len && nl != NULL) {
            text++;                     /* satır sonunu atla */
        }
    } while (*text != '\0');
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

/** @brief Son yazılan satırın sıra numarası (yeni satırları izlemek için başlangıç). */
uint32_t script_log_seq(void)
{
    uint32_t seq;

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    seq = s_seq;
    xSemaphoreGive(s_mutex);
    return seq;
}
