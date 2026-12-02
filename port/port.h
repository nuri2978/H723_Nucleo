/**
 * @file    port.h
 * @brief   Donanım soyutlama sözleşmesi (port katmanı).
 *
 * core/ altındaki kodun donanımdan istediği her şey buradadır. Yeni bir mikro
 * denetleyici/kart eklemek için port/<seri>/ altında bu fonksiyonlar ve
 * port_config.h (flash yerleşimi, kart pinleri) sağlanır. Ayrıca port şunları
 * sağlar:
 *   - port_cmsis.h  : CMSIS cihaz başlığı (SystemCoreClock, __NVIC_PRIO_BITS)
 *   - script/periph.h fonksiyonları (Lua ADC/DAC/PWM/I2C/SPI/UART sürücüsü)
 *   - gpio/pin_manager.h fonksiyonları (STM32 HAL ailesi için port/stm32 ortak)
 *   - linker script, startup dosyası
 *
 * Kural: core/ hiçbir zaman HAL ya da cihaz register başlığı include etmez;
 * yalnızca port.h, port_config.h ve (Cortex-M çekirdek register'ları için)
 * port_cmsis.h kullanır.
 */
#ifndef PORT_H
#define PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "port_config.h"

/* ======================================================================== */
/*  Sistem                                                                    */
/* ======================================================================== */

/**
 * @brief main()'in en başında çağrılır: startup'ın kapsamadığı RAM bölümlerini
 *        hazırlar (ör. ITCM kodu, DTCM .bss). Saat ve HAL'e dokunmaz.
 */
void port_early_init(void);

/**
 * @brief Saat ağacı, cache/MPU, HAL ve kart GPIO'ları (LED, buton).
 *        Zamanlayıcıdan önce bir kez çağrılır.
 */
void port_init(void);

/** @brief Çekirdek saat frekansı (Hz). */
uint32_t port_cpu_hz(void);

/** @brief Serbest çalışan çevrim sayacı (DWT); süre ölçümü için. */
uint32_t port_cycles(void);

/** @brief Cache'leri RAM'e yazıp sistemi yeniden başlatır. */
void port_reset(void) __attribute__((noreturn));

/**
 * @brief Reset sebebini (yerelleştirilmiş metin) döndürür. port_init'te yakalanır.
 */
const char *port_reset_cause(void);

/** @brief Benzersiz cihaz kimliği (96 bit UID'den türetilmiş metin, en az 25 bayt). */
void port_device_id(char *out, size_t cap);

/* ======================================================================== */
/*  Konsol UART                                                               */
/* ======================================================================== */

/** @brief Kesmeden çağrılan alım callback'i (her bayt için). */
typedef void (*port_rx_fn)(uint8_t c);

/** @brief Konsol UART'ını başlatır; alınan her bayt rx'e verilir (kesme bağlamı). */
void port_console_init(uint32_t baud, port_rx_fn rx);

/**
 * @brief Bekleyerek (register seviyesinde) yazar. Kesmeler kapalıyken ve hata
 *        işleyicisinde de çalışmalıdır; kilit almaz.
 */
void port_console_write(const void *data, size_t len);

/* ======================================================================== */
/*  Dahili flash                                                              */
/* ======================================================================== */

/** @brief addr'yi içeren sektörün boyutu; flash dışıysa 0. */
uint32_t port_flash_sector_size(uint32_t addr);

/**
 * @brief [addr, addr+len) aralığındaki sektörleri siler. addr sektör başı olmalı.
 *        Zamanlayıcı çalışırken de güvenlidir (kaçan tick'ler telafi edilir).
 * @return 0 başarılı, <0 hata
 */
int port_flash_erase(uint32_t addr, uint32_t len);

/**
 * @brief Veriyi yazar ve doğrular. addr PORT_FLASH_WRITE_UNIT hizalı olmalı;
 *        son eksik birim 0xFF ile tamamlanır.
 * @return 0 başarılı, <0 hata
 */
int port_flash_write(uint32_t addr, const void *data, size_t len);

/* ======================================================================== */
/*  Uygulamaya geçiş ve reset'e dayanıklı bayrak                              */
/* ======================================================================== */

/**
 * @brief Uygulamaya atlar: MSP ve VTOR'u ayarlar, Reset_Handler'ını çağırır.
 *        Yalnızca açılışın en başında (çevre birimleri başlatılmadan) çağrılır.
 */
void port_jump(uint32_t app_base) __attribute__((noreturn));

/* ======================================================================== */
/*  RNG, RTC, sensörler                                                       */
/* ======================================================================== */

/** @brief 32 bit rastgele sayı (donanım RNG; yoksa en iyi kaynak). Task güvenli. */
uint32_t port_rng_u32(void);

/** @brief RTC'yi başlatır. Saat kaynağı yoksa false (yazılım saati kullanılır). */
bool port_rtc_init(void);

/** @brief RTC'den UTC unix zamanı. */
uint32_t port_rtc_get(void);

/** @brief RTC'yi ayarlar. */
void port_rtc_set(uint32_t unix_time);

/**
 * @brief Çip sıcaklığı ve besleme gerilimi (destek yoksa false).
 * @param[out] temp_x10 0,1 °C
 */
bool port_sensors_read(int32_t *temp_x10, uint32_t *vdda_mv);

/* ======================================================================== */
/*  Kart                                                                      */
/* ======================================================================== */

/** @brief Kart LED'leri (yoksa yok sayılır). */
typedef enum {
    PORT_LED_HEARTBEAT = 0,     /* yaşıyorum göstergesi (script'lere devredilebilir) */
    PORT_LED_STATUS,            /* fabrika ayarı, güncelleme */
    PORT_LED_ERROR              /* ölümcül hata */
} port_led_t;

/** @brief LED'i yakar/söndürür. */
void port_led_set(port_led_t led, bool on);

/** @brief Kullanıcı butonu basılı mı (yoksa false)? */
bool port_button_pressed(void);

#endif /* PORT_H */
