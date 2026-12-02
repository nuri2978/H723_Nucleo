/**
 * @file    factory_reset.h
 * @brief   B1 butonu açılışta 5 sn basılı tutulursa ağ ve kullanıcı ayarlarını sıfırlama.
 */
#ifndef FACTORY_RESET_H
#define FACTORY_RESET_H

#include <stdbool.h>

/**
 * @brief Açılışta B1'i kontrol eder; basılıysa 5 sn boyunca LD2'yi yakıp söndürerek
 *        bekler. Zamanlayıcıdan önce çağrılır (HAL_Delay kullanır).
 * @return Buton 5 sn boyunca basılı kaldıysa true
 */
bool factory_reset_requested(void);

/** @brief Ağ ayarlarını, kullanıcıları ve rolleri varsayılana döndürür. */
void factory_reset_apply(void);

#endif /* FACTORY_RESET_H */
