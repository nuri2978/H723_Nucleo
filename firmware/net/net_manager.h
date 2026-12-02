/**
 * @file    net_manager.h
 * @brief   Ağ arayüzü yönetimi: lwIP başlatma, IP yapılandırması, DHCP yedeği,
 *          güvenli uygulama (rollback) ve kalıcı ayar ("cfg/net.json").
 *
 * Güvenli uygulama: yeni ayar uygulanır ama kaydedilmez; 60 sn içinde yeni
 * adrese başarılı bir web girişi gelirse kaydedilir, gelmezse eski ayara dönülür.
 */
#ifndef NET_MANAGER_H
#define NET_MANAGER_H

#include <stdbool.h>
#include <stdint.h>

#include "drivers/ethernetif.h"
#include "util/app_err.h"

#define NET_HOSTNAME_MAX     31
#define NET_DHCP_TIMEOUT_MS  10000U
#define NET_ROLLBACK_MS      60000U
#define NET_APPLY_DELAY_MS   500U

/** @brief Adres alma modu. */
typedef enum {
    NET_MODE_STATIC = 0,
    NET_MODE_DHCP   = 1
} net_mode_t;

/**
 * @brief Ağ ayarı. Adresler ağ bayt sırasında (ip4_addr_t.addr).
 *        DHCP modunda ip/mask/gw/dns, DHCP başarısız olursa kullanılacak yedek adrestir.
 */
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
    net_mode_t mode;            /* fiilen kullanılan mod (DHCP yedeğinde statik) */
    eth_link_t link;
    uint8_t    mac[6];
    uint32_t   ip, mask, gw, dns;
    bool       has_lease;
    uint32_t   lease_server;
    uint32_t   lease_left_s;
    bool       dhcp_fallback;   /* DHCP zaman aşımı -> yedek statik adres */
    bool       rollback_pending;
} net_status_t;

/** @brief Fabrika ağ ayarlarını doldurur (statik 192.168.10.50/24, h723). */
void net_config_defaults(net_config_t *cfg);

/**
 * @brief Kayıtlı ayarı yükler, lwIP'yi başlatır, netif'i ekler ve NetMgr task'ını açar.
 *        Zamanlayıcı çalışırken bir task'tan çağrılmalıdır.
 */
void net_init(void);

/** @brief Anlık durumu doldurur. */
void net_get_status(net_status_t *st);

/** @brief Hedef (uygulanan ya da uygulanacak) ayarın kopyası. */
void net_get_config(net_config_t *cfg);

/**
 * @brief Ayarı doğrular ve ~500 ms sonra uygulanmak üzere sıraya koyar
 *        (yanıt istemciye ulaşabilsin diye).
 * @param rollback true ise güvenli uygulama
 */
app_err_t net_request_apply(const net_config_t *cfg, bool rollback);

/**
 * @brief Başarılı web girişi bildirimi. Güvenli uygulama bekleniyorsa ve giriş
 *        kartın güncel adresine yapıldıysa ayar kalıcı hale getirilir.
 * @param local_ip İsteğin ulaştığı kart adresi (ağ bayt sırası)
 */
void net_on_login(uint32_t local_ip);

#endif /* NET_MANAGER_H */
