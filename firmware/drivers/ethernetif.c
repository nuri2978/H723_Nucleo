/**
 * @file    ethernetif.c
 * @brief   lwIP <-> STM32H7 HAL ETH köprüsü (sıfır kopyalı RX).
 *
 * RX: Alım buffer'ları D2 SRAM'de (cache'siz) özel bir havuzdan verilir ve
 *     pbuf_custom olarak doğrudan lwIP'ye aktarılır.
 * TX: pbuf zinciri descriptor'lara bağlanır; payload'lar cache'li AXI SRAM'de
 *     olabileceğinden göndermeden önce D-cache temizlenir.
 */
#include "drivers/ethernetif.h"

#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#include "lwip/pbuf.h"
#include "lwip/tcpip.h"
#include "netif/etharp.h"

#include "board.h"
#include "core/mpu_cache.h"
#include "lan8742.h"
#include "sys/log.h"
#include "drivers/rng.h"

#define ETH_RX_BUFFER_SIZE   1536U
#define ETH_RX_BUFFER_CNT    12U
#define ETH_TX_TIMEOUT_MS    100U
#define ETH_LINK_POLL_MS     500U
#define ETHIF_TASK_STACK     512U       /* word */
#define ETHIF_TASK_PRIO      6U
#define ETH_STATS_PERIOD_MS  5000U          /* teşhis satırı periyodu */
#define ETH_STATS_ALWAYS_MS  120000U        /* açılıştan sonra bu süre boyunca her periyotta yaz */

/** @brief Sıfır kopyalı RX buffer'ı: pbuf_custom başlığı + 32 bayt hizalı veri. */
typedef struct {
    struct pbuf_custom pbuf;
    uint8_t data[ETH_RX_BUFFER_SIZE] __attribute__((aligned(32)));
} rx_buffer_t;

/* --- DMA alanı (D2 SRAM, MPU ile cache'siz) ----------------------------- */
static ETH_DMADescTypeDef s_rx_desc[ETH_RX_DESC_CNT] __attribute__((section(".eth_desc")));
static ETH_DMADescTypeDef s_tx_desc[ETH_TX_DESC_CNT] __attribute__((section(".eth_desc")));
static rx_buffer_t        s_rx_pool[ETH_RX_BUFFER_CNT] __attribute__((section(".eth_rxbuf")));

/* --- Sürücü durumu ------------------------------------------------------- */
static ETH_HandleTypeDef        s_heth;
static ETH_TxPacketConfigTypeDef s_tx_cfg;
static lan8742_Object_t         s_phy;
static SemaphoreHandle_t        s_rx_sem;
static SemaphoreHandle_t        s_tx_sem;
static rx_buffer_t             *s_rx_free[ETH_RX_BUFFER_CNT];
static volatile uint32_t        s_rx_free_cnt;
static volatile bool            s_rx_starved;
static uint8_t                  s_mac[6];
static volatile eth_link_t      s_link;
static volatile eth_diag_t      s_diag;
static volatile bool            s_error_pending;

/* ======================================================================== */
/*  PHY MDIO erişim katmanı (LAN8742 sürücüsü için)                          */
/* ======================================================================== */

/** @brief PHY IO başlatma: MDC saat bölücüsünü HCLK'a göre ayarlar. */
static int32_t phy_io_init(void)
{
    HAL_ETH_SetMDIOClockRange(&s_heth);
    return 0;
}

/** @brief PHY IO kapatma (bir şey yapmaz). */
static int32_t phy_io_deinit(void)
{
    return 0;
}

/** @brief MDIO üzerinden PHY register'ı okur. */
static int32_t phy_io_read(uint32_t addr, uint32_t reg, uint32_t *val)
{
    return (HAL_ETH_ReadPHYRegister(&s_heth, addr, reg, val) == HAL_OK) ? 0 : -1;
}

/** @brief MDIO üzerinden PHY register'ına yazar. */
static int32_t phy_io_write(uint32_t addr, uint32_t reg, uint32_t val)
{
    return (HAL_ETH_WritePHYRegister(&s_heth, addr, reg, val) == HAL_OK) ? 0 : -1;
}

/** @brief PHY sürücüsünün zaman aşımları için ms sayacı. */
static int32_t phy_io_tick(void)
{
    return (int32_t)HAL_GetTick();
}

static lan8742_IOCtx_t s_phy_io = {
    phy_io_init, phy_io_deinit, phy_io_write, phy_io_read, phy_io_tick
};

/* ======================================================================== */
/*  RX buffer havuzu                                                          */
/* ======================================================================== */

/**
 * @brief lwIP bir RX pbuf'ını serbest bıraktığında buffer'ı havuza iade eder.
 *        Havuz tükenmişse EthIf task'ı descriptor'ları yeniden doldurmak için uyandırılır.
 */
static void rx_pbuf_free(struct pbuf *p)
{
    rx_buffer_t *buf = (rx_buffer_t *)p;
    bool wake;

    taskENTER_CRITICAL();
    s_rx_free[s_rx_free_cnt++] = buf;
    wake = s_rx_starved;
    s_rx_starved = false;
    taskEXIT_CRITICAL();

    if (wake) {
        xSemaphoreGive(s_rx_sem);
    }
}

/** @brief Havuzdaki tüm buffer'ları boş listeye koyar. */
static void rx_pool_init(void)
{
    for (uint32_t i = 0; i < ETH_RX_BUFFER_CNT; i++) {
        s_rx_free[i] = &s_rx_pool[i];
    }
    s_rx_free_cnt = ETH_RX_BUFFER_CNT;
}

/**
 * @brief HAL, boş bir RX descriptor'ı için buffer istediğinde çağırır.
 */
void HAL_ETH_RxAllocateCallback(uint8_t **buff)
{
    rx_buffer_t *buf = NULL;

    taskENTER_CRITICAL();
    if (s_rx_free_cnt > 0U) {
        buf = s_rx_free[--s_rx_free_cnt];
    } else {
        s_rx_starved = true;
        s_diag.rx_alloc_fail++;
    }
    taskEXIT_CRITICAL();

    if (buf == NULL) {
        *buff = NULL;
        return;
    }
    buf->pbuf.custom_free_function = rx_pbuf_free;
    pbuf_alloced_custom(PBUF_RAW, 0, PBUF_REF, &buf->pbuf, buf->data, ETH_RX_BUFFER_SIZE);
    *buff = buf->data;
}

/**
 * @brief HAL, alınan bir çerçevenin parçalarını bağlamak için çağırır.
 *        Parçalar pbuf zinciri olarak birleştirilir.
 */
void HAL_ETH_RxLinkCallback(void **start, void **end, uint8_t *buff, uint16_t len)
{
    struct pbuf **head = (struct pbuf **)start;
    struct pbuf **tail = (struct pbuf **)end;
    struct pbuf *p = (struct pbuf *)(buff - offsetof(rx_buffer_t, data));

    p->next    = NULL;
    p->tot_len = 0;
    p->len     = len;

    if (*head == NULL) {
        *head = p;
    } else {
        (*tail)->next = p;
    }
    *tail = p;

    for (struct pbuf *q = *head; q != NULL; q = q->next) {
        q->tot_len = (u16_t)(q->tot_len + len);
    }
}

/**
 * @brief Gönderimi tamamlanan pbuf'ı serbest bırakır (ReleaseTxPacket içinden).
 */
void HAL_ETH_TxFreeCallback(uint32_t *buff)
{
    pbuf_free((struct pbuf *)buff);
}

/** @brief RX tamamlandı kesmesi: EthIf task'ını uyandırır. */
void HAL_ETH_RxCpltCallback(ETH_HandleTypeDef *heth)
{
    BaseType_t woken = pdFALSE;

    (void)heth;
    xSemaphoreGiveFromISR(s_rx_sem, &woken);
    portYIELD_FROM_ISR(woken);
}

/** @brief TX tamamlandı kesmesi: bekleyen gönderimi uyandırır. */
void HAL_ETH_TxCpltCallback(ETH_HandleTypeDef *heth)
{
    BaseType_t woken = pdFALSE;

    (void)heth;
    xSemaphoreGiveFromISR(s_tx_sem, &woken);
    portYIELD_FROM_ISR(woken);
}

/**
 * @brief DMA hata kesmesi: hatayı kaydeder ve EthIf task'ını uyandırır.
 *        Log ISR'da yazılmaz; task bağlamında raporlanır.
 */
void HAL_ETH_ErrorCallback(ETH_HandleTypeDef *heth)
{
    BaseType_t woken = pdFALSE;

    s_diag.dma_errors++;
    s_diag.last_dma_error = HAL_ETH_GetDMAError(heth);
    s_error_pending = true;
    xSemaphoreGiveFromISR(s_rx_sem, &woken);
    portYIELD_FROM_ISR(woken);
}

/** @brief ETH global kesme işleyicisi. */
void ETH_IRQHandler(void)
{
    HAL_ETH_IRQHandler(&s_heth);
}

/* ======================================================================== */
/*  MSP: pinler, saatler, NVIC                                                */
/* ======================================================================== */

/**
 * @brief Bir porttaki RMII pinlerini AF11 olarak yapılandırır.
 */
static void rmii_pins(GPIO_TypeDef *port, uint32_t pins)
{
    GPIO_InitTypeDef gpio = {0};

    gpio.Pin       = pins;
    gpio.Mode      = GPIO_MODE_AF_PP;
    gpio.Pull      = GPIO_NOPULL;
    gpio.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio.Alternate = GPIO_AF11_ETH;
    HAL_GPIO_Init(port, &gpio);
}

/**
 * @brief HAL_ETH_Init tarafından çağrılır: saatleri, RMII pinlerini ve kesmeyi açar.
 */
void HAL_ETH_MspInit(ETH_HandleTypeDef *heth)
{
    (void)heth;
    __HAL_RCC_ETH1MAC_CLK_ENABLE();
    __HAL_RCC_ETH1TX_CLK_ENABLE();
    __HAL_RCC_ETH1RX_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOG_CLK_ENABLE();

    rmii_pins(GPIOA, GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_7);
    rmii_pins(GPIOB, GPIO_PIN_13);
    rmii_pins(GPIOC, GPIO_PIN_1 | GPIO_PIN_4 | GPIO_PIN_5);
    rmii_pins(GPIOG, GPIO_PIN_11 | GPIO_PIN_13);

    HAL_NVIC_SetPriority(ETH_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(ETH_IRQn);
}

/* ======================================================================== */
/*  lwIP arayüzü                                                              */
/* ======================================================================== */

/**
 * @brief Cihaza özgü MAC adresi üretir: ST OUI (00:80:E1) + UID özeti.
 */
static void make_mac(uint8_t mac[6])
{
    uint32_t h = HAL_GetUIDw0() ^ (HAL_GetUIDw1() * 31U) ^ (HAL_GetUIDw2() * 131U);

    mac[0] = 0x00;
    mac[1] = 0x80;
    mac[2] = 0xE1;
    mac[3] = (uint8_t)(h >> 16);
    mac[4] = (uint8_t)(h >> 8);
    mac[5] = (uint8_t)h;
}

/**
 * @brief Bir pbuf zincirini ETH DMA ile gönderir.
 *        lwIP core kilidi altında çağrılır (tek eşzamanlı çağıran).
 */
static err_t low_level_output(struct netif *netif, struct pbuf *p)
{
    ETH_BufferTypeDef bufs[ETH_TX_DESC_CNT];
    uint32_t i = 0;
    err_t err;

    (void)netif;
    memset(bufs, 0, sizeof bufs);
    for (struct pbuf *q = p; q != NULL; q = q->next) {
        if (i >= ETH_TX_DESC_CNT) {
            return ERR_IF;
        }
        bufs[i].buffer = q->payload;
        bufs[i].len    = q->len;
        if (i > 0U) {
            bufs[i - 1U].next = &bufs[i];
        }
        dcache_clean_range(q->payload, q->len);
        i++;
    }

    s_tx_cfg.Length   = p->tot_len;
    s_tx_cfg.TxBuffer = bufs;
    s_tx_cfg.pData    = p;

    HAL_ETH_ReleaseTxPacket(&s_heth);
    pbuf_ref(p);
    do {
        if (HAL_ETH_Transmit_IT(&s_heth, &s_tx_cfg) == HAL_OK) {
            s_diag.tx_frames++;
            err = ERR_OK;
        } else if ((HAL_ETH_GetError(&s_heth) & HAL_ETH_ERROR_BUSY) != 0U) {
            /* Descriptor'lar dolu: bir gönderimin bitmesini bekle. */
            if (xSemaphoreTake(s_tx_sem, pdMS_TO_TICKS(ETH_TX_TIMEOUT_MS)) != pdTRUE) {
                s_diag.tx_timeouts++;
                pbuf_free(p);
                return ERR_TIMEOUT;
            }
            HAL_ETH_ReleaseTxPacket(&s_heth);
            err = ERR_BUF;
        } else {
            s_diag.tx_errors++;
            pbuf_free(p);
            err = ERR_IF;
        }
    } while (err == ERR_BUF);

    return err;
}

/**
 * @brief ETH MAC/DMA'yı ve PHY'yi başlatır; netif alanlarını doldurur.
 */
err_t ethernetif_init(struct netif *netif)
{
    make_mac(s_mac);
    rx_pool_init();

    s_rx_sem = xSemaphoreCreateBinary();
    s_tx_sem = xSemaphoreCreateBinary();
    if (s_rx_sem == NULL || s_tx_sem == NULL) {
        return ERR_MEM;
    }

    s_heth.Instance            = ETH;
    s_heth.Init.MACAddr        = s_mac;
    s_heth.Init.MediaInterface = HAL_ETH_RMII_MODE;
    s_heth.Init.TxDesc         = s_tx_desc;
    s_heth.Init.RxDesc         = s_rx_desc;
    s_heth.Init.RxBuffLen      = ETH_RX_BUFFER_SIZE;
    if (HAL_ETH_Init(&s_heth) != HAL_OK) {
        return ERR_IF;
    }

    memset(&s_tx_cfg, 0, sizeof s_tx_cfg);
    s_tx_cfg.Attributes   = ETH_TX_PACKETS_FEATURES_CSUM | ETH_TX_PACKETS_FEATURES_CRCPAD;
    s_tx_cfg.ChecksumCtrl = ETH_CHECKSUM_IPHDR_PAYLOAD_INSERT_PHDR_CALC;
    s_tx_cfg.CRCPadCtrl   = ETH_CRC_PAD_INSERT;

    netif->name[0]    = 's';
    netif->name[1]    = 't';
    netif->output     = etharp_output;
    netif->linkoutput = low_level_output;
    netif->hwaddr_len = ETH_HWADDR_LEN;
    memcpy(netif->hwaddr, s_mac, ETH_HWADDR_LEN);
    netif->mtu        = 1500;
    netif->flags     |= NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET;

    LAN8742_RegisterBusIO(&s_phy, &s_phy_io);
    if (LAN8742_Init(&s_phy) != LAN8742_STATUS_OK) {
        return ERR_IF;
    }
    return ERR_OK;
}

/**
 * @brief Bekleyen tüm RX çerçevelerini okuyup lwIP'ye iletir.
 */
static void rx_drain(struct netif *netif)
{
    struct pbuf *p = NULL;

    while (HAL_ETH_ReadData(&s_heth, (void **)&p) == HAL_OK) {
        if (p != NULL) {
            s_diag.rx_frames++;
            if (netif->input(p, netif) != ERR_OK) {
                pbuf_free(p);
            }
        }
        p = NULL;
    }
}

/**
 * @brief PHY durumunu okur; değiştiyse MAC'i yeniden ayarlar ve lwIP'ye bildirir.
 */
static void link_poll(struct netif *netif)
{
    int32_t st = LAN8742_GetLinkState(&s_phy);
    bool up = (st >= LAN8742_STATUS_100MBITS_FULLDUPLEX && st <= LAN8742_STATUS_10MBITS_HALFDUPLEX);

    if (up && !s_link.up) {
        ETH_MACConfigTypeDef mac;
        eth_link_t l = { true, 100, true };

        if (st == LAN8742_STATUS_100MBITS_HALFDUPLEX) { l.full_duplex = false; }
        if (st == LAN8742_STATUS_10MBITS_FULLDUPLEX)  { l.speed_mbps = 10; }
        if (st == LAN8742_STATUS_10MBITS_HALFDUPLEX)  { l.speed_mbps = 10; l.full_duplex = false; }

        HAL_ETH_GetMACConfig(&s_heth, &mac);
        mac.Speed      = (l.speed_mbps == 100U) ? ETH_SPEED_100M : ETH_SPEED_10M;
        mac.DuplexMode = l.full_duplex ? ETH_FULLDUPLEX_MODE : ETH_HALFDUPLEX_MODE;
        HAL_ETH_SetMACConfig(&s_heth, &mac);
        HAL_ETH_Start_IT(&s_heth);

        s_link = l;
        s_diag.link_changes++;
        log_printf("eth: link up %u Mbps %s", l.speed_mbps, l.full_duplex ? "full" : "half");
        LOCK_TCPIP_CORE();
        netif_set_link_up(netif);
        UNLOCK_TCPIP_CORE();
    } else if (!up && s_link.up) {
        HAL_ETH_Stop_IT(&s_heth);
        s_link.up = false;
        s_diag.link_changes++;
        log_printf("eth: link down (PHY durum %ld)", (long)st);
        LOCK_TCPIP_CORE();
        netif_set_link_down(netif);
        UNLOCK_TCPIP_CORE();
    }
}

/**
 * @brief DMA'nın fatal bus error vb. ile durması sonrası MAC/DMA'yı baştan kurar.
 *        Descriptor'larda kalan RX buffer'ları ve gönderilmemiş TX pbuf'ları
 *        serbest bırakılır; link yoklaması ETH'yi yeniden başlatır.
 */
static void eth_recover(struct netif *netif)
{
    LOCK_TCPIP_CORE();
    netif_set_link_down(netif);
    s_link.up = false;

    CLEAR_BIT(s_heth.Instance->DMACTCR, ETH_DMACTCR_ST);
    CLEAR_BIT(s_heth.Instance->DMACRCR, ETH_DMACRCR_SR);
    CLEAR_BIT(s_heth.Instance->MACCR, ETH_MACCR_RE | ETH_MACCR_TE);
    HAL_NVIC_DisableIRQ(ETH_IRQn);

    for (uint32_t i = 0; i < ETH_RX_DESC_CNT; i++) {
        if (s_rx_desc[i].BackupAddr0 != 0U) {
            struct pbuf *p = (struct pbuf *)((uint8_t *)s_rx_desc[i].BackupAddr0 - offsetof(rx_buffer_t, data));
            rx_pbuf_free(p);
            s_rx_desc[i].BackupAddr0 = 0;
        }
    }
    for (uint32_t i = 0; i < ETH_TX_DESC_CNT; i++) {
        if (s_heth.TxDescList.PacketAddress[i] != NULL) {
            pbuf_free((struct pbuf *)s_heth.TxDescList.PacketAddress[i]);
            s_heth.TxDescList.PacketAddress[i] = NULL;
        }
    }
    if (s_heth.RxDescList.pRxStart != NULL) {
        pbuf_free((struct pbuf *)s_heth.RxDescList.pRxStart);
        s_heth.RxDescList.pRxStart = NULL;
    }

    s_heth.gState = HAL_ETH_STATE_RESET;
    if (HAL_ETH_Init(&s_heth) != HAL_OK) {
        log_printf("eth: yeniden başlatma başarısız");
    }
    s_diag.recoveries++;
    UNLOCK_TCPIP_CORE();
}

/**
 * @brief Bekleyen DMA hatasını raporlar; DMA durmuşsa kurtarma yapar.
 */
static void handle_errors(struct netif *netif)
{
    if (!s_error_pending) {
        return;
    }
    s_error_pending = false;
    log_printf("eth: DMA hatası 0x%08lX (DMACSR 0x%08lX DMADSR 0x%08lX, durum %lu)",
               (unsigned long)s_diag.last_dma_error, (unsigned long)s_heth.Instance->DMACSR,
               (unsigned long)s_heth.Instance->DMADSR, (unsigned long)s_heth.gState);
    if (s_heth.gState == HAL_ETH_STATE_ERROR) {
        log_printf("eth: fatal bus error, Ethernet yeniden başlatılıyor");
        eth_recover(netif);
    }
}

/**
 * @brief Çalışmayan bir task'ın kaydedilmiş PC ve LR değerlerini okur.
 *
 * FreeRTOS ARM_CM4F portu bağlamı task stack'ine şu sırayla kaydeder:
 * r4-r11, EXC_RETURN, (FPU kullanılmışsa s16-s31), ardından donanım çerçevesi
 * r0-r3, r12, lr, pc, xpsr. TCB'nin ilk alanı pxTopOfStack'tir.
 */
static void task_saved_pc(TaskHandle_t t, uint32_t *pc, uint32_t *lr)
{
    const uint32_t *sp = *(uint32_t *const *)t;
    const uint32_t exc_return = sp[8];
    const uint32_t *hw = sp + 9 + (((exc_return & 0x10U) == 0U) ? 16U : 0U);

    *lr = hw[5];
    *pc = hw[6];
}

/**
 * @brief tcpip_thread'in durumunu ve takıldığı adresi loglar (teşhis).
 */
static void tcpip_thread_log(void)
{
    static const char *const states[] = { "run", "rdy", "blk", "sus", "del", "?" };
    TaskHandle_t t = xTaskGetHandle("tcpip_thread");
    eTaskState st;
    uint32_t pc = 0, lr = 0;

    if (t == NULL) {
        log_printf("eth: tcpip_thread bulunamadı");
        return;
    }
    st = eTaskGetState(t);
    if (st != eRunning) {
        task_saved_pc(t, &pc, &lr);
    }
    rng_stats_t r;
    rng_stats(&r);
    log_printf("eth: tcpip_thread %s PC %08lX LR %08lX stack boş %lu B | RNG çağrı %lu kurtarma %lu "
               "başarısız %lu yedek %lu SR %02lX",
               states[st <= eDeleted ? st : 5], (unsigned long)pc, (unsigned long)lr,
               (unsigned long)(uxTaskGetStackHighWaterMark(t) * sizeof(StackType_t)),
               (unsigned long)r.calls, (unsigned long)r.recoveries, (unsigned long)r.resets,
               (unsigned long)r.fallbacks, (unsigned long)r.sr);
}

/**
 * @brief Teşhis için Ethernet sayaçlarını periyodik olarak loglar.
 *        Açılıştan sonraki 2 dk her 5 sn'de, sonra yalnızca değişiklik olursa.
 */
static void stats_log(void)
{
    static TickType_t last;
    static uint32_t last_rx, last_tx;
    const TickType_t now = xTaskGetTickCount();
    eth_diag_t d;

    if ((now - last) < pdMS_TO_TICKS(ETH_STATS_PERIOD_MS)) {
        return;
    }
    last = now;
    ethernetif_diag(&d);
    if (now > pdMS_TO_TICKS(ETH_STATS_ALWAYS_MS) && d.rx_frames == last_rx && d.tx_frames == last_tx) {
        return;
    }
    last_rx = d.rx_frames;
    last_tx = d.tx_frames;
    log_printf("eth: rx %lu tx %lu txTO %lu txErr %lu havuz %lu tükenme %lu dmaErr %lu | "
               "DMACSR %08lX DMADSR %08lX MMC rxU %lu txG %lu",
               (unsigned long)d.rx_frames, (unsigned long)d.tx_frames, (unsigned long)d.tx_timeouts,
               (unsigned long)d.tx_errors, (unsigned long)d.rx_pool_free, (unsigned long)d.rx_alloc_fail,
               (unsigned long)d.dma_errors, (unsigned long)d.dmacsr, (unsigned long)d.dmadsr,
               (unsigned long)d.mmc_rx_unicast, (unsigned long)d.mmc_tx_good);
    tcpip_thread_log();
}

/**
 * @brief EthIf task gövdesi: RX semaforunu bekler (en fazla 100 ms; kesme
 *        kaçsa da alım yoklanır), hataları işler, link'i yoklar.
 */
static void ethif_task(void *arg)
{
    struct netif *netif = arg;
    TickType_t last_poll = 0;

    for (;;) {
        (void)xSemaphoreTake(s_rx_sem, pdMS_TO_TICKS(100));
        handle_errors(netif);
        if (s_link.up) {
            rx_drain(netif);
        }
        stats_log();
        if ((xTaskGetTickCount() - last_poll) >= pdMS_TO_TICKS(ETH_LINK_POLL_MS)) {
            last_poll = xTaskGetTickCount();
            link_poll(netif);
        }
    }
}

/**
 * @brief EthIf task'ını oluşturur.
 */
void ethernetif_start_task(struct netif *netif)
{
    xTaskCreate(ethif_task, "EthIf", ETHIF_TASK_STACK, netif, ETHIF_TASK_PRIO, NULL);
}

/**
 * @brief Teşhis sayaçlarını ve önemli register'ları kopyalar.
 */
void ethernetif_diag(eth_diag_t *d)
{
    taskENTER_CRITICAL();
    memcpy(d, (const void *)&s_diag, sizeof *d);
    d->rx_pool_free = s_rx_free_cnt;
    taskEXIT_CRITICAL();
    d->hal_state      = s_heth.gState;
    d->dmacsr         = ETH->DMACSR;
    d->dmadsr         = ETH->DMADSR;
    d->dmacier        = ETH->DMACIER;
    d->maccr          = ETH->MACCR;
    d->mmc_rx_unicast = ETH->MMCRUPGR;
    d->mmc_rx_crc_err = ETH->MMCRCRCEPR;
    d->mmc_tx_good    = ETH->MMCTPCGR;
}

/**
 * @brief Bağlantı durumunun bir kopyasını döndürür.
 */
eth_link_t ethernetif_link(void)
{
    eth_link_t l;

    l.up          = s_link.up;
    l.speed_mbps  = s_link.speed_mbps;
    l.full_duplex = s_link.full_duplex;
    return l;
}
