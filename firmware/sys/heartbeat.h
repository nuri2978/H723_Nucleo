/**
 * @file    heartbeat.h
 * @brief   LD1 (PB0) üzerinde 1 Hz "yaşıyorum" göstergesi.
 */
#ifndef HEARTBEAT_H
#define HEARTBEAT_H

#include <stdbool.h>

/** @brief LED pinini hazırlar ve Heartbeat task'ını başlatır. */
void heartbeat_start_task(void);

/**
 * @brief Heartbeat'i durdurur/başlatır. Durdurulduğunda LED söndürülür ve
 *        pin, pin yöneticisi üzerinden script'lere devredilebilir hale gelir.
 * @return İşlem yapıldıysa true (pin script tarafından tutuluyorsa false)
 */
bool heartbeat_set_enabled(bool enable);

/** @brief Heartbeat'in etkin olup olmadığını döndürür. */
bool heartbeat_is_enabled(void);

#endif /* HEARTBEAT_H */
