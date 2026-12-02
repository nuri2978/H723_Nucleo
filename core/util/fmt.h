/**
 * @file    fmt.h
 * @brief   Adres ve süre biçimlendirme yardımcıları.
 */
#ifndef FMT_H
#define FMT_H

#include <stddef.h>
#include <stdint.h>

/** @brief Ağ bayt sıralı IPv4 adresini "a.b.c.d" olarak yazar (buf >= 16). */
void fmt_ip(uint32_t ip_net, char *buf, size_t cap);

/** @brief MAC adresini "00:80:E1:2A:4F:10" olarak yazar (buf >= 18). */
void fmt_mac(const uint8_t mac[6], char *buf, size_t cap);

/**
 * @brief "a.b.c.d" metnini ağ bayt sıralı adrese çevirir.
 * @return Geçerliyse 1, değilse 0
 */
int fmt_parse_ip(const char *s, uint32_t *ip_net);

#endif /* FMT_H */
