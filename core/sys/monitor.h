/**
 * @file    monitor.h
 * @brief   Sistem izleme: task CPU yüzdeleri, toplam CPU yükü, sıcaklık, VDDA.
 *
 * Monitor task'ı 1 sn'de bir örnek alır; menü bu önbelleği okur, böylece
 * ekran yenilemeleri uxTaskGetSystemState maliyetini taşımaz.
 */
#ifndef MONITOR_H
#define MONITOR_H

#include <stddef.h>
#include <stdint.h>

#define MONITOR_MAX_TASKS 24

/** @brief Tek bir task'ın son ölçüm aralığındaki durumu. */
typedef struct {
    char     name[16];
    char     state[4];      /* "run" "rdy" "blk" "sus" "del" */
    uint8_t  prio;
    uint32_t stack_free;    /* high-water mark, bayt */
    uint16_t cpu_x10;       /* %, 0.1 hassasiyet */
} monitor_task_t;

/** @brief Son ölçülen sistem değerleri. */
typedef struct {
    uint16_t cpu_x10;       /* toplam CPU yükü (100 - IDLE) */
    int32_t  temp_x10;      /* 0.1 °C */
    uint32_t vdda_mv;
} monitor_sys_t;

/** @brief Monitor task'ını oluşturur. */
void monitor_start_task(void);

/** @brief Son sistem ölçümünü kopyalar. */
void monitor_get_sys(monitor_sys_t *out);

/**
 * @brief Son task tablosunu kopyalar.
 * @return Kopyalanan task sayısı
 */
size_t monitor_get_tasks(monitor_task_t *out, size_t max);

/**
 * @brief Reset sebebi: önceki açılış hatayla bittiyse hata türü, aksi halde
 *        port'un bildirdiği donanım sebebi.
 */
const char *monitor_reset_cause(void);

#endif /* MONITOR_H */
