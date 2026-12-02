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

/** @brief Teşhis sayaçları ve register görüntüsü (terminaldeki 'eth' komutu). */
typedef struct {
    uint32_t rx_frames;         /* lwIP'ye verilen çerçeve */
    uint32_t tx_frames;         /* DMA'ya verilen çerçeve */
    uint32_t tx_timeouts;       /* descriptor beklerken zaman aşımı */
    uint32_t tx_errors;
    uint32_t rx_alloc_fail;     /* RX havuzu boş kaldı */
    uint32_t dma_errors;        /* abnormal interrupt sayısı */
    uint32_t last_dma_error;    /* son DMAErrorCode */
    uint32_t recoveries;        /* hata sonrası yeniden başlatma */
    uint32_t link_changes;
    uint32_t rx_pool_free;
    uint32_t hal_state;
    uint32_t dmacsr, dmadsr, dmacier, maccr;
    uint32_t mmc_rx_unicast, mmc_rx_crc_err, mmc_tx_good;
} eth_diag_t;

/** @brief Teşhis bilgisini doldurur. */
void ethernetif_diag(eth_diag_t *d);

/** @brief Son bilinen bağlantı durumunu döndürür. */
eth_link_t ethernetif_link(void);

#endif /* ETHERNETIF_H */
