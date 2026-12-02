/**
 * @file    ethernetif.h
 * @brief   STM32H7 ETH + LAN8742 PHY için lwIP ağ arayüzü sürücüsü.
 */
#ifndef ETHERNETIF_H
#define ETHERNETIF_H

#include <stdbool.h>
#include <stdint.h>

#include "lwip/err.h"
#include "lwip/netif.h"

/** @brief PHY bağlantı durumu. */
typedef struct {
    bool     up;
    uint16_t speed_mbps;    /* 10 / 100 */
    bool     full_duplex;
} eth_link_t;

/**
 * @brief netif_add() için başlatma fonksiyonu: MAC, PHY ve DMA'yı kurar.
 */
err_t ethernetif_init(struct netif *netif);

/**
 * @brief "EthIf" task'ını başlatır: RX paketlerini lwIP'ye iletir ve
 *        500 ms'de bir PHY bağlantı durumunu kontrol eder.
 */
void ethernetif_start_task(struct netif *netif);

/** @brief Son bilinen bağlantı durumunu döndürür. */
eth_link_t ethernetif_link(void);

#endif /* ETHERNETIF_H */
