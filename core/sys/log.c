/**
 * @file    log.c
 * @brief   Mutex korumalı konsol logu ve konsol girişi (port katmanının UART'ı).
 */
#include "sys/log.h"

#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "stream_buffer.h"
#include "task.h"

#include "port.h"

#define LOG_LINE_MAX   192
#define LOG_RX_BUFFER  2048           /* kod yapıştırma ve YMODEM blokları için */
static SemaphoreHandle_t    s_mutex;
static StreamBufferHandle_t s_rx;
static volatile bool        s_quiet;

/* Son log satırları (menü açıkken UART'a yazılmayan satırlar dahil) */
#define LOG_HIST_LINES 48
#define LOG_HIST_LEN   100
static char     s_hist[LOG_HIST_LINES][LOG_HIST_LEN];
static uint32_t s_hist_seq;                 /* yazılan son satırın numarası (1'den başlar) */

/**
 * @brief Kesmeden çağrılır: alınan baytı konsol buffer'ına koyar.
 */
static void rx_isr(uint8_t c)
{
    BaseType_t woken = pdFALSE;

    if (s_rx != NULL) {
        xStreamBufferSendFromISR(s_rx, &c, 1, &woken);
    }
    portYIELD_FROM_ISR(woken);
}

/**
 * @brief Konsol UART'ını (port katmanı) ve alım buffer'ını hazırlar.
 *        Zamanlayıcıdan önce çağrılır.
 */
void log_init(void)
{
    s_mutex = xSemaphoreCreateMutex();
    s_rx = xStreamBufferCreate(LOG_RX_BUFFER, 1);
    port_console_init(PORT_CONSOLE_BAUD, rx_isr);
}

/**
 * @brief Konsoldan bir karakter bekler.
 */
int log_getc(uint32_t timeout_ms)
{
    uint8_t c;

    return xStreamBufferReceive(s_rx, &c, 1, pdMS_TO_TICKS(timeout_ms)) == 1U ? (int)c : -1;
}

/**
 * @brief Zamanlayıcı çalışıyorsa log mutex'ini alır.
 * @return Mutex alındıysa true (bırakılması gerekir)
 */
static int log_lock(void)
{
    if (s_mutex != NULL && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        xSemaphoreTake(s_mutex, portMAX_DELAY);
        return 1;
    }
    return 0;
}

/**
 * @brief Ham baytları UART'a bloklayarak gönderir.
 */
void log_write_raw(const char *s, unsigned len)
{
    int locked = log_lock();

    port_console_write(s, len);
    if (locked) {
        xSemaphoreGive(s_mutex);
    }
}

/**
 * @brief Sistem log satırlarını geçici olarak susturur (ör. YMODEM aktarımı
 *        sırasında araya giren satırlar protokolü bozmasın diye).
 */
void log_set_quiet(bool quiet)
{
    s_quiet = quiet;
}

/** @brief Sistem logu şu an susturulmuş mu? */
bool log_is_quiet(void)
{
    return s_quiet;
}

/**
 * @brief Satırı geçmiş halkasına ekler (zamanlayıcı çalışıyorsa kritik bölgede).
 */
static void hist_add(const char *line, int len)
{
    const bool rtos = (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING);
    char *dst;

    if (len >= LOG_HIST_LEN) {
        len = LOG_HIST_LEN - 1;
    }
    if (rtos) {
        vTaskSuspendAll();
    }
    s_hist_seq++;
    dst = s_hist[s_hist_seq % LOG_HIST_LINES];
    memcpy(dst, line, (size_t)len);
    dst[len] = '\0';
    if (rtos) {
        (void)xTaskResumeAll();
    }
}

/**
 * @brief Geçmişteki seq > *since olan ilk satırı kopyalar.
 * @return Satır bulunduysa true (*since ilerletilir)
 */
bool log_history_next(uint32_t *since, char *out, size_t cap)
{
    bool found = false;

    vTaskSuspendAll();
    if (*since < s_hist_seq) {
        const uint32_t oldest = (s_hist_seq > LOG_HIST_LINES) ? s_hist_seq - LOG_HIST_LINES + 1U : 1U;
        if (*since < oldest - 1U) {
            *since = oldest - 1U;
        }
        (*since)++;
        snprintf(out, cap, "%s", s_hist[*since % LOG_HIST_LINES]);
        found = true;
    }
    (void)xTaskResumeAll();
    return found;
}

/** @brief Konsol giriş buffer'ında bekleyen bayt var mı (yapıştırma algılama)? */
bool log_rx_pending(void)
{
    return xStreamBufferBytesAvailable(s_rx) > 0U;
}

/**
 * @brief Konsol giriş buffer'ını boşaltır (bekleyen karakterleri atar).
 */
void log_rx_flush(void)
{
    (void)xStreamBufferReset(s_rx);
}

/**
 * @brief Zaman damgalı log satırı biçimlendirir ve gönderir.
 */
void log_printf(const char *fmt, ...)
{
    char    line[LOG_LINE_MAX];
    va_list ap;
    const uint32_t ms = (uint32_t)(xTaskGetTickCount() * (1000U / configTICK_RATE_HZ));
    int n;

    n = snprintf(line, sizeof line, "[%5lu.%03lu] ", (unsigned long)(ms / 1000U),
                     (unsigned long)(ms % 1000U));

    va_start(ap, fmt);
    n += vsnprintf(line + n, sizeof line - (size_t)n, fmt, ap);
    va_end(ap);

    if (n > (int)sizeof line - 3) {
        n = (int)sizeof line - 3;
    }
    /* Mesaj zaten '\n' ile bitiyorsa tekrar ekleme. */
    if (n > 0 && line[n - 1] == '\n') {
        n--;
    }
    hist_add(line, n);
    if (s_quiet) {
        return;                         /* menü/YMODEM açık: yalnızca geçmişe yazıldı */
    }
    line[n++] = '\r';
    line[n++] = '\n';
    log_write_raw(line, (unsigned)n);
}
