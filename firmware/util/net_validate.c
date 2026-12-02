/**
 * @file    net_validate.c
 * @brief   Ağ ayarı doğrulama.
 */
#include "util/net_validate.h"

#include <ctype.h>
#include <string.h>

/** @brief Ağ bayt sırasındaki adresi host sırasına çevirir. */
static uint32_t to_host(uint32_t net)
{
    const uint8_t *b = (const uint8_t *)&net;

    return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3];
}

/** @brief Ardışık 1 maskesi kontrolü: ~m, 2^k - 1 biçiminde olmalı. */
bool net_mask_valid(uint32_t mask_net)
{
    const uint32_t m = to_host(mask_net);
    const uint32_t inv = ~m;

    return m != 0U && (inv & (inv + 1U)) == 0U;
}

/** @brief Statik ayar tutarlılığı. */
app_err_t net_validate_static(uint32_t ip, uint32_t mask, uint32_t gw)
{
    const uint32_t i = to_host(ip), m = to_host(mask), g = to_host(gw);
    const uint32_t net = i & m, bc = net | ~m;

    if (!net_mask_valid(mask)) {
        return APP_ERR(400, "Geçersiz alt ağ maskesi");
    }
    if (m != 0xFFFFFFFFU && (i == net || i == bc)) {
        return APP_ERR(400, "IP, ağ ya da broadcast adresi olamaz");
    }
    if (g != 0U && (g & m) != net) {
        return APP_ERR(400, "Ağ geçidi aynı alt ağda olmalı");
    }
    return APP_OK;
}

/** @brief Hostname karakter/uzunluk kuralı. */
bool net_hostname_valid(const char *host)
{
    const size_t n = strlen(host);

    if (n == 0U || n > 31U) {
        return false;
    }
    for (size_t k = 0; k < n; k++) {
        if (!isalnum((unsigned char)host[k]) && host[k] != '-') {
            return false;
        }
    }
    return true;
}
