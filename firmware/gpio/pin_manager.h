/**
 * @file    pin_manager.h
 * @brief   GPIO sahiplik yöneticisi: derleme zamanı izin listesi + çalışma anı sahiplik tablosu.
 *
 * - Yalnızca SCRIPT_ALLOWED_PINS listesindeki pinler script'lere verilebilir.
 *   Ethernet RMII, ST-Link VCP, SWD ve bootloader pinleri listede ASLA yer almaz.
 * - Bir pin sahiplenildiğinde mevcut yapılandırması (GPIO_InitTypeDef + AF +
 *   çıkış seviyesi) saklanır; bırakıldığında aynen geri yüklenir.
 * - Pin bir periferde kayıtlıysa sahiplenmeden önce periferin deinit
 *   fonksiyonu çağrılır, son pin bırakıldığında periferin init'i geri çağrılır.
 * - Sistem pinleri (ör. heartbeat LED'i) OWNER_SYSTEM olarak işaretlenir ve
 *   sistem bırakana kadar script'e verilmez.
 */
#ifndef PIN_MANAGER_H
#define PIN_MANAGER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PM_PORT_COUNT  8U       /* A..H */
#define PM_PIN_COUNT   16U

/** @brief Pin sahipleri. */
typedef enum {
    OWNER_NONE = 0,
    OWNER_SYSTEM,
    OWNER_SCRIPT
} pm_owner_t;

/** @brief Pin modları (script API'si ile aynı numaralar). */
typedef enum {
    PM_MODE_INPUT      = 0,
    PM_MODE_OUTPUT_PP  = 1,
    PM_MODE_INPUT_PU   = 2,
    PM_MODE_INPUT_PD   = 3
} pm_mode_t;

/** @brief Hata kodları. */
#define PM_OK             0
#define PM_ERR_ARG       (-1)   /* geçersiz port/pin/mod */
#define PM_ERR_DENIED    (-2)   /* izin listesinde değil */
#define PM_ERR_BUSY      (-3)   /* başka bir sahipte */
#define PM_ERR_NOT_OWNER (-4)   /* çağıran sahip değil */

/* ---------------------------------------------------------------------------
 * Script'lere açık pinler: { port, pin }  (port: 0=A ... 7=H)
 *   LD1 PB0 (heartbeat bırakılınca), LD2 PE1, LD3 PB14, B1 PC13,
 *   Zio/Arduino başlıklarındaki serbest GPIO'lar.
 * Hariç: PA1 PA2 PA7 PB13 PC1 PC4 PC5 PG11 PG13 (RMII), PD8 PD9 (VCP),
 *        PA13 PA14 PB3 (SWD/SWO), PA11 PA12 (USB/DFU), PC14 PC15 (LSE), PH0 PH1 (HSE).
 * ------------------------------------------------------------------------- */
#ifndef SCRIPT_ALLOWED_PINS
#define SCRIPT_ALLOWED_PINS                                                    \
    { 1, 0 },  { 4, 1 },  { 1, 14 }, { 2, 13 },                               \
    { 0, 3 },  { 0, 5 },  { 0, 6 },  { 1, 1 },  { 1, 2 },  { 1, 8 },  { 1, 9 },\
    { 2, 0 },  { 2, 2 },  { 2, 3 },  { 2, 6 },  { 2, 7 },  { 2, 8 },  { 2, 9 },\
    { 3, 0 },  { 3, 1 },  { 3, 2 },  { 3, 3 },  { 3, 4 },  { 3, 5 },  { 3, 6 },\
    { 3, 7 },  { 3, 14 }, { 3, 15 },                                           \
    { 4, 2 },  { 4, 7 },  { 4, 8 },  { 4, 9 },  { 4, 10 }, { 4, 11 }, { 4, 12 },\
    { 4, 13 }, { 4, 14 }, { 4, 15 },                                           \
    { 5, 12 }, { 5, 13 }, { 5, 14 }, { 5, 15 },                                \
    { 6, 0 },  { 6, 1 },  { 6, 9 },  { 6, 14 }
#endif

/** @brief Periferin tekrar başlatma/kapatma kancası. */
typedef void (*pm_periph_fn)(void);

/** @brief Tabloyu sıfırlar. Açılışta bir kez. */
void pm_init(void);

/** @brief Pin derleme zamanı izin listesinde mi? */
bool pm_is_allowed(uint32_t port, uint32_t pin);

/** @brief Pinin şu anki sahibi. */
pm_owner_t pm_owner(uint32_t port, uint32_t pin);

/**
 * @brief Pini sahiplenir: yapılandırmayı saklar, gerekiyorsa periferi kapatır,
 *        pini HAL_GPIO_DeInit ile serbest bırakır.
 */
int pm_claim(uint32_t port, uint32_t pin, pm_owner_t owner);

/** @brief Pini bırakır ve eski yapılandırmasını geri yükler. */
int pm_release(uint32_t port, uint32_t pin, pm_owner_t owner);

/**
 * @brief Sahibin tüm pinlerini bırakır.
 * @param[out] list "PB14, PC13" biçiminde liste (NULL olabilir)
 * @return Bırakılan pin sayısı
 */
size_t pm_release_all(pm_owner_t owner, char *list, size_t cap);

/**
 * @brief Sistem fonksiyonu için pini işaretler/bırakır (ör. heartbeat LED'i).
 *        Yapılandırma saklanmaz; sistem pini kendisi yönetir.
 * @return PM_OK veya pin script'teyse PM_ERR_BUSY
 */
int pm_set_system(uint32_t port, uint32_t pin, bool owned);

/**
 * @brief Bir periferin kullandığı pinleri kaydeder. Bu pinlerden biri
 *        sahiplenildiğinde deinit, hepsi bırakıldığında reinit çağrılır.
 */
int pm_register_periph(uint32_t port, uint16_t pin_mask, const char *name,
                       pm_periph_fn deinit, pm_periph_fn reinit);

/** @brief Sahip olunan pinin modunu ayarlar. */
int pm_mode(uint32_t port, uint32_t pin, pm_owner_t owner, pm_mode_t mode);

/** @brief Sahip olunan pine yazar (BSRR). */
int pm_write(uint32_t port, uint32_t pin, pm_owner_t owner, bool level);

/** @brief Sahip olunan çıkış pinini ters çevirir (ODR'ye göre, BSRR ile). */
int pm_toggle(uint32_t port, uint32_t pin, pm_owner_t owner);

/** @brief Sahip olunan pini okur (IDR). <0 hata. */
int pm_read(uint32_t port, uint32_t pin, pm_owner_t owner);

/** @brief "PB14" biçiminde pin adı. */
void pm_pin_name(uint32_t port, uint32_t pin, char out[5]);

#endif /* PIN_MANAGER_H */
