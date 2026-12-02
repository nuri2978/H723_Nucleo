/**
 * @file    net_manager.c
 * @brief   lwIP netif yaşam döngüsü ve IP yapılandırması.
 */
#include "net/net_manager.h"

#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#include "lwip/dhcp.h"
#include "lwip/dns.h"
#include "lwip/ip4_addr.h"
#include "lwip/netif.h"
#include "lwip/prot/dhcp.h"
#include "lwip/tcpip.h"

#include "sys/log.h"

static struct netif s_netif;
static net_config_t s_cfg;

/**
 * @brief Fabrika ayarlarını doldurur.
 */
void net_config_defaults(net_config_t *cfg)
{
    memset(cfg, 0, sizeof *cfg);
    cfg->mode = NET_MODE_STATIC;
    cfg->ip   = PP_HTONL(LWIP_MAKEU32(192, 168, 1, 50));
    cfg->mask = PP_HTONL(LWIP_MAKEU32(255, 255, 255, 0));
    cfg->gw   = PP_HTONL(LWIP_MAKEU32(192, 168, 1, 1));
    cfg->dns  = PP_HTONL(LWIP_MAKEU32(192, 168, 1, 1));
    strcpy(cfg->host, "h723");
}

/**
 * @brief tcpip_init tamamlandığında semaforu verir.
 */
static void tcpip_ready(void *arg)
{
    xSemaphoreGive((SemaphoreHandle_t)arg);
}

/**
 * @brief Adres değiştiğinde log yazar (lwIP status callback).
 */
static void netif_status_cb(struct netif *nif)
{
    char ip[16];

    if (netif_is_up(nif) && !ip4_addr_isany_val(*netif_ip4_addr(nif))) {
        ip4addr_ntoa_r(netif_ip4_addr(nif), ip, sizeof ip);
        log_printf("net: IP %s", ip);
    }
}

/**
 * @brief Statik adresleri veya DHCP'yi netif'e uygular. Core kilidi altında çağrılır.
 */
static void apply_locked(const net_config_t *cfg)
{
    ip4_addr_t ip, mask, gw, dns;

    netif_set_hostname(&s_netif, s_cfg.host);
    if (cfg->mode == NET_MODE_DHCP) {
        ip4_addr_set_zero(&ip);
        netif_set_addr(&s_netif, &ip, &ip, &ip);
        dhcp_start(&s_netif);
    } else {
        dhcp_release_and_stop(&s_netif);
        ip.addr   = cfg->ip;
        mask.addr = cfg->mask;
        gw.addr   = cfg->gw;
        dns.addr  = cfg->dns;
        netif_set_addr(&s_netif, &ip, &mask, &gw);
        dns_setserver(0, &dns);
    }
}

/**
 * @brief lwIP'yi başlatır, Ethernet arayüzünü ekler ve ayarı uygular.
 */
void net_init(const net_config_t *cfg)
{
    SemaphoreHandle_t ready = xSemaphoreCreateBinary();
    ip4_addr_t zero;

    s_cfg = *cfg;
    tcpip_init(tcpip_ready, ready);
    xSemaphoreTake(ready, portMAX_DELAY);
    vSemaphoreDelete(ready);

    ip4_addr_set_zero(&zero);
    LOCK_TCPIP_CORE();
    if (netif_add(&s_netif, &zero, &zero, &zero, NULL, ethernetif_init, tcpip_input) == NULL) {
        UNLOCK_TCPIP_CORE();
        log_printf("net: HATA, Ethernet başlatılamadı");
        return;
    }
    netif_set_default(&s_netif);
    netif_set_status_callback(&s_netif, netif_status_cb);
    netif_set_up(&s_netif);
    apply_locked(&s_cfg);
    UNLOCK_TCPIP_CORE();

    ethernetif_start_task(&s_netif);
}

/**
 * @brief Arayüzün anlık adreslerini, bağlantıyı ve DHCP kira bilgisini toplar.
 */
void net_get_status(net_status_t *st)
{
    memset(st, 0, sizeof *st);
    st->mode = s_cfg.mode;
    st->link = ethernetif_link();

    LOCK_TCPIP_CORE();
    memcpy(st->mac, s_netif.hwaddr, sizeof st->mac);
    st->ip   = netif_ip4_addr(&s_netif)->addr;
    st->mask = netif_ip4_netmask(&s_netif)->addr;
    st->gw   = netif_ip4_gw(&s_netif)->addr;
    st->dns  = ip_2_ip4(dns_getserver(0))->addr;

    struct dhcp *d = netif_dhcp_data(&s_netif);
    if (s_cfg.mode == NET_MODE_DHCP && d != NULL && d->state == DHCP_STATE_BOUND) {
        st->has_lease    = true;
        st->lease_server = ip_2_ip4(&d->server_ip_addr)->addr;
        st->lease_left_s = (d->t0_timeout > d->lease_used)
                         ? (uint32_t)(d->t0_timeout - d->lease_used) * DHCP_COARSE_TIMER_SECS : 0U;
    }
    UNLOCK_TCPIP_CORE();
}

/**
 * @brief Uygulanan ayarın kopyasını döndürür.
 */
void net_get_config(net_config_t *cfg)
{
    *cfg = s_cfg;
}

/**
 * @brief Giriş bildirimi. (Adım 5: güvenli uygulama onayı burada yapılacak.)
 */
void net_on_login(uint32_t local_ip)
{
    (void)local_ip;
}
