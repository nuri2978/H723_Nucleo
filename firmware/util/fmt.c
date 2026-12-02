/**
 * @file    fmt.c
 * @brief   Biçimlendirme yardımcıları (lwIP'ye bağımlı değil, host'ta test edilebilir).
 */
#include "util/fmt.h"

#include <stdio.h>

/**
 * @brief IPv4 adresini noktalı ondalık biçime çevirir.
 */
void fmt_ip(uint32_t ip_net, char *buf, size_t cap)
{
    const uint8_t *b = (const uint8_t *)&ip_net;   /* bellekte a,b,c,d sırası */

    snprintf(buf, cap, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
}

/**
 * @brief MAC adresini büyük harf hex, ':' ayraçlı biçime çevirir.
 */
void fmt_mac(const uint8_t mac[6], char *buf, size_t cap)
{
    snprintf(buf, cap, "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

/**
 * @brief Katı IPv4 ayrıştırıcı: tam 4 oktet, her biri 0-255, 1-3 rakam.
 */
int fmt_parse_ip(const char *s, uint32_t *ip_net)
{
    uint8_t b[4];

    for (int i = 0; i < 4; i++) {
        unsigned v = 0;
        int digits = 0;

        while (*s >= '0' && *s <= '9') {
            v = v * 10U + (unsigned)(*s - '0');
            if (++digits > 3 || v > 255U) {
                return 0;
            }
            s++;
        }
        if (digits == 0) {
            return 0;
        }
        b[i] = (uint8_t)v;
        if (i < 3) {
            if (*s != '.') {
                return 0;
            }
            s++;
        }
    }
    if (*s != '\0') {
        return 0;
    }
    *ip_net = (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
    return 1;
}
