/**
 * @file    monitor.c
 * @brief   Monitor task'ı: iki örnek arasındaki run-time farkından task CPU %.
 */
#include "sys/monitor.h"

#include <stdbool.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"
#include "port.h"
#include "cortexm/crash.h"

#define MONITOR_PERIOD_MS 1000U

/** @brief Önceki örnekteki task sayaçları (xTaskNumber ile eşleştirilir). */
typedef struct {
    UBaseType_t number;
    uint32_t    runtime;
} prev_sample_t;

static SemaphoreHandle_t s_lock;
static monitor_sys_t     s_sys;
static monitor_task_t    s_tasks[MONITOR_MAX_TASKS];
static size_t            s_task_count;

static TaskStatus_t      s_status[MONITOR_MAX_TASKS];
static prev_sample_t     s_prev[MONITOR_MAX_TASKS];
static size_t            s_prev_count;
static uint32_t          s_prev_total;

/**
 * @brief FreeRTOS task durumunu API'deki kısa koda çevirir.
 */
static const char *state_code(eTaskState st)
{
    switch (st) {
    case eRunning:   return "run";
    case eReady:     return "rdy";
    case eBlocked:   return "blk";
    case eSuspended: return "sus";
    default:         return "del";
    }
}

/**
 * @brief Task numarasına göre önceki örnekteki sayacı bulur.
 * @return Bulunursa true
 */
static bool prev_lookup(UBaseType_t number, uint32_t *runtime)
{
    for (size_t i = 0; i < s_prev_count; i++) {
        if (s_prev[i].number == number) {
            *runtime = s_prev[i].runtime;
            return true;
        }
    }
    return false;
}

/**
 * @brief Task tablosunu örnekler, farkları hesaplar ve önbelleği günceller.
 */
static void sample_tasks(void)
{
    uint32_t total_now = runtime_stats_now();
    UBaseType_t n = uxTaskGetSystemState(s_status, MONITOR_MAX_TASKS, NULL);
    uint32_t elapsed = total_now - s_prev_total;
    uint32_t idle_x10 = 1000;
    monitor_task_t tmp[MONITOR_MAX_TASKS];

    for (UBaseType_t i = 0; i < n; i++) {
        const TaskStatus_t *t = &s_status[i];
        uint32_t prev = 0;
        uint32_t delta = prev_lookup(t->xTaskNumber, &prev) ? t->ulRunTimeCounter - prev : 0U;
        uint32_t cpu = (elapsed > 0U) ? (uint32_t)(((uint64_t)delta * 1000U) / elapsed) : 0U;

        if (cpu > 1000U) {
            cpu = 1000U;
        }
        strncpy(tmp[i].name, t->pcTaskName, sizeof tmp[i].name - 1U);
        tmp[i].name[sizeof tmp[i].name - 1U] = '\0';
        strcpy(tmp[i].state, state_code(t->eCurrentState));
        tmp[i].prio       = (uint8_t)t->uxCurrentPriority;
        tmp[i].stack_free = (uint32_t)t->usStackHighWaterMark * sizeof(StackType_t);
        tmp[i].cpu_x10    = (uint16_t)cpu;
        if (t->xHandle == xTaskGetIdleTaskHandle()) {
            idle_x10 = cpu;
        }
    }

    /* Sonraki fark için sayaçları sakla. */
    for (UBaseType_t i = 0; i < n; i++) {
        s_prev[i].number  = s_status[i].xTaskNumber;
        s_prev[i].runtime = s_status[i].ulRunTimeCounter;
    }
    s_prev_count = n;
    s_prev_total = total_now;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    memcpy(s_tasks, tmp, sizeof(monitor_task_t) * n);
    s_task_count = n;
    s_sys.cpu_x10 = (uint16_t)(1000U - idle_x10);
    xSemaphoreGive(s_lock);
}

/**
 * @brief Sıcaklık ve VDDA'yı ölçüp önbelleğe yazar.
 */
static void sample_sensors(void)
{
    int32_t  temp;
    uint32_t vdda;

    if (port_sensors_read(&temp, &vdda)) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
        s_sys.temp_x10 = temp;
        s_sys.vdda_mv  = vdda;
        xSemaphoreGive(s_lock);
    }
}

/**
 * @brief Monitor task gövdesi: periyodik örnekleme.
 */
static void monitor_task(void *arg)
{
    TickType_t last = xTaskGetTickCount();

    (void)arg;
    for (;;) {
        sample_tasks();
        sample_sensors();
        vTaskDelayUntil(&last, pdMS_TO_TICKS(MONITOR_PERIOD_MS));
    }
}

/**
 * @brief Monitor task'ını oluşturur (sensörler port katmanında ilk okumada başlatılır).
 */
void monitor_start_task(void)
{
    s_lock = xSemaphoreCreateMutex();
    xTaskCreate(monitor_task, "Monitor", 512, NULL, 2, NULL);
}

/**
 * @brief Sistem ölçümlerinin bir kopyasını döndürür.
 */
void monitor_get_sys(monitor_sys_t *out)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_sys;
    xSemaphoreGive(s_lock);
}

/**
 * @brief Task tablosunun bir kopyasını döndürür.
 */
size_t monitor_get_tasks(monitor_task_t *out, size_t max)
{
    size_t n;

    xSemaphoreTake(s_lock, portMAX_DELAY);
    n = s_task_count < max ? s_task_count : max;
    memcpy(out, s_tasks, sizeof(monitor_task_t) * n);
    xSemaphoreGive(s_lock);
    return n;
}

/** @brief Reset sebebi (hata kaydı öncelikli). */
const char *monitor_reset_cause(void)
{
    const char *crash = crash_previous();

    return (crash != NULL) ? crash : port_reset_cause();
}
