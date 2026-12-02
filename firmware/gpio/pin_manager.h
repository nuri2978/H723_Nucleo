/**
 * @file    pin_manager.h
 * @brief   GPIO sahiplik yöneticisi: derleme zamanı kilitli pin listesi + çalışma anı sahiplik tablosu.
 *
 * - Script'ler tüm pinleri kullanabilir; yalnızca firmware/config/script_pins.h
 *   dosyasındaki SCRIPT_LOCKED_PINS listesi kilitlidir (Ethernet RMII, ST-Link
 *   VCP, SWD, saat ve USB pinleri varsayılan olarak kilitli).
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
#define PM_ERR_DENIED    (-2)   /* kilitli pin */
#define PM_ERR_BUSY      (-3)   /* başka bir sahipte */
#define PM_ERR_NOT_OWNER (-4)   /* çağıran sahip değil */

/* Kilitli pinler (script'ler asla kullanamaz): firmware/config/script_pins.h */

/** @brief Periferin tekrar başlatma/kapatma kancası. */
typedef void (*pm_periph_fn)(void);

/** @brief Tabloyu sıfırlar. Açılışta bir kez. */
void pm_init(void);

/** @brief Pin script'lere açık mı (kilitli değil ve kılıfta mevcut)? */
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

/**
 * @brief Sahip olunan pini HAL GPIO değerleriyle kurar (alternatif fonksiyon, analog vb.).
 * @param mode  GPIO_MODE_xxx   @param pull GPIO_NOPULL/PULLUP/PULLDOWN
 * @param speed GPIO_SPEED_xxx  @param af   GPIO_AFx_xxx (AF değilse 0)
 */
int pm_configure(uint32_t port, uint32_t pin, pm_owner_t owner,
                 uint32_t mode, uint32_t pull, uint32_t speed, uint32_t af);

/** @brief Sahip olunan pini okur (IDR). <0 hata. */
int pm_read(uint32_t port, uint32_t pin, pm_owner_t owner);

/** @brief "PB14" biçiminde pin adı. */
void pm_pin_name(uint32_t port, uint32_t pin, char out[5]);

#endif /* PIN_MANAGER_H */
