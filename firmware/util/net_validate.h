/**
 * @file    net_validate.h
 * @brief   Statik IP ayarı doğrulama kuralları (arayüzdeki validateNet ile aynı).
 */
#ifndef NET_VALIDATE_H
#define NET_VALIDATE_H

#include <stdbool.h>
#include <stdint.h>

#include "util/app_err.h"

/** @brief Maske sıfırdan farklı ve ardışık 1'lerden mi oluşuyor? (ağ bayt sırası) */
bool net_mask_valid(uint32_t mask_net);

/**
 * @brief IP/maske/ağ geçidi tutarlılığı.
 *        - maske geçerli, IP ağ ya da broadcast adresi değil (/32 hariç)
 *        - ağ geçidi verilmişse (0 değilse) aynı alt ağda
 * Tüm adresler ağ bayt sırasındadır.
 */
app_err_t net_validate_static(uint32_t ip, uint32_t mask, uint32_t gw);

/** @brief Hostname kuralı: ^[a-zA-Z0-9-]{1,31}$ */
bool net_hostname_valid(const char *host);

#endif /* NET_VALIDATE_H */
