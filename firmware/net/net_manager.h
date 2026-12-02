/**
 * @file    net_manager.h
 * @brief   Ağ arayüzü yönetimi: lwIP başlatma, IP yapılandırması, durum sorgulama.
 */
#ifndef NET_MANAGER_H
#define NET_MANAGER_H

#include <stdbool.h>
#include <stdint.h>

#include "drivers/ethernetif.h"

#define NET_HOSTNAME_MAX 31

/** @brief Adres alma modu. */
typedef enum {
    NET_MODE_STATIC = 0,
    NET_MODE_DHCP   = 1
} net_mode_t;

/** @brief Kalıcı ağ ayarı. Adresler ağ bayt sırasında (ip4_addr_t.addr). */
typedef struct {
    net_mode_t mode;
    uint32_t   ip;
    uint32_t   mask;
    uint32_t   gw;
    uint32_t   dns;
    char       host[NET_HOSTNAME_MAX + 1];
} net_config_t;

/** @brief Anlık ağ durumu. */
typedef struct {
    net_mode_t mode;            /* fiilen kullanılan mod */
    eth_link_t link;
    uint8_t    mac[6];
    uint32_t   ip, mask, gw, dns;
    bool       has_lease;
    uint32_t   lease_server;
    uint32_t   lease_left_s;
} net_status_t;

/** @brief Fabrika ağ ayarlarını doldurur (statik 192.168.1.50/24, h723). */
void net_config_defaults(net_config_t *cfg);

/**
 * @brief lwIP'yi (tcpip_thread) başlatır, netif'i ekler ve ayarı uygular.
 *        Bir task içinden (zamanlayıcı çalışırken) çağrılmalıdır.
 */
void net_init(const net_config_t *cfg);

/** @brief Anlık durumu doldurur. */
void net_get_status(net_status_t *st);

/** @brief Şu an uygulanan ayarın kopyasını döndürür. */
void net_get_config(net_config_t *cfg);

/**
 * @brief Başarılı web girişi bildirimi. Güvenli uygulama (rollback) bekleniyorsa
 *        ve giriş yeni adrese yapıldıysa ayar kalıcı hale getirilir.
 * @param local_ip İsteğin ulaştığı kart adresi (ağ bayt sırası)
 */
void net_on_login(uint32_t local_ip);

#endif /* NET_MANAGER_H */
