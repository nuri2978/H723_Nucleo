/**
 * @file    pin_manager.c
 * @brief   Pin sahiplik tablosu ve yapılandırma saklama/geri yükleme.
 */
#include "gpio/pin_manager.h"
#include "script_pins.h"

#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"
#include "stm32h7xx_hal.h"

#define PM_MAX_PERIPHS 4

/** @brief Pinin sahiplenmeden önceki durumu. */
typedef struct {
    GPIO_InitTypeDef init;
    GPIO_PinState    level;
    bool             clock_was_on;
} pm_saved_t;

/** @brief Pin başına kayıt. */
typedef struct {
    pm_owner_t owner;
    bool       saved_valid;
    pm_saved_t saved;
} pm_entry_t;

/** @brief Pin kullanan periferin kaydı. */
typedef struct {
    uint32_t     port;
    uint16_t     mask;
    uint16_t     taken;         /* sahiplenilmiş pinler */
    const char  *name;
    pm_periph_fn deinit;
    pm_periph_fn reinit;
} pm_periph_t;

typedef struct {
    uint8_t port;
    uint8_t pin;
} pm_pin_t;

#define PIN_LOCK(p, n) { (uint8_t)(#p[0] - 'A'), (n) },
static const pm_pin_t k_locked[] = { SCRIPT_LOCKED_PINS };
#undef PIN_LOCK

static GPIO_TypeDef *const k_ports[PM_PORT_COUNT] = {
    GPIOA, GPIOB, GPIOC, GPIOD, GPIOE, GPIOF, GPIOG, GPIOH
};

static pm_entry_t        s_tab[PM_PORT_COUNT][PM_PIN_COUNT];
static pm_periph_t       s_periphs[PM_MAX_PERIPHS];
static size_t            s_periph_count;
static SemaphoreHandle_t s_mutex;

/** @brief Tablo kilidini alır (zamanlayıcı başlamadan önce gerekmez). */
static void lock(void)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        xSemaphoreTake(s_mutex, portMAX_DELAY);
    }
}

/** @brief Tablo kilidini bırakır. */
static void unlock(void)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        xSemaphoreGive(s_mutex);
    }
}

/** @brief Port/pin aralık kontrolü. */
static bool valid(uint32_t port, uint32_t pin)
{
    return port < PM_PORT_COUNT && pin < PM_PIN_COUNT;
}

/** @brief GPIO portunun saatini açar; önceden açık mıydı döndürür. */
static bool port_clock_enable(uint32_t port)
{
    const uint32_t bit = RCC_AHB4ENR_GPIOAEN << port;
    const bool was_on = (RCC->AHB4ENR & bit) != 0U;

    RCC->AHB4ENR |= bit;
    (void)RCC->AHB4ENR;
    return was_on;
}

/**
 * @brief Pinin register'lardaki mevcut yapılandırmasını GPIO_InitTypeDef'e çevirir.
 */
static void snapshot(uint32_t port, uint32_t pin, pm_saved_t *s)
{
    GPIO_TypeDef *g = k_ports[port];
    const uint32_t moder = (g->MODER >> (pin * 2U)) & 3U;
    const uint32_t otype = (g->OTYPER >> pin) & 1U;
    static const uint32_t speeds[4] = {
        GPIO_SPEED_FREQ_LOW, GPIO_SPEED_FREQ_MEDIUM, GPIO_SPEED_FREQ_HIGH, GPIO_SPEED_FREQ_VERY_HIGH
    };
    static const uint32_t pulls[4] = { GPIO_NOPULL, GPIO_PULLUP, GPIO_PULLDOWN, GPIO_NOPULL };

    memset(&s->init, 0, sizeof s->init);
    s->init.Pin   = 1UL << pin;
    s->init.Pull  = pulls[(g->PUPDR >> (pin * 2U)) & 3U];
    s->init.Speed = speeds[(g->OSPEEDR >> (pin * 2U)) & 3U];
    s->init.Alternate = (g->AFR[pin >> 3U] >> ((pin & 7U) * 4U)) & 0xFU;
    switch (moder) {
    case 0:  s->init.Mode = GPIO_MODE_INPUT; break;
    case 1:  s->init.Mode = otype ? GPIO_MODE_OUTPUT_OD : GPIO_MODE_OUTPUT_PP; break;
    case 2:  s->init.Mode = otype ? GPIO_MODE_AF_OD : GPIO_MODE_AF_PP; break;
    default: s->init.Mode = GPIO_MODE_ANALOG; break;
    }
    s->level = ((g->ODR >> pin) & 1U) ? GPIO_PIN_SET : GPIO_PIN_RESET;
}

/** @brief Saklanan yapılandırmayı geri yükler (önce çıkış seviyesi). */
static void restore(uint32_t port, const pm_saved_t *s)
{
    GPIO_InitTypeDef init = s->init;

    HAL_GPIO_WritePin(k_ports[port], (uint16_t)init.Pin, s->level);
    HAL_GPIO_Init(k_ports[port], &init);
}

/** @brief Pini kullanan kayıtlı periferi bulur. */
static pm_periph_t *find_periph(uint32_t port, uint32_t pin)
{
    for (size_t i = 0; i < s_periph_count; i++) {
        if (s_periphs[i].port == port && (s_periphs[i].mask & (1U << pin)) != 0U) {
            return &s_periphs[i];
        }
    }
    return NULL;
}

/**
 * @brief Pin script'lere açık mı? Kilitli listede olmamalı ve LQFP144 kılıfta
 *        bulunmalı (H portunda yalnızca PH0/PH1 var; ikisi de kilitli).
 */
bool pm_is_allowed(uint32_t port, uint32_t pin)
{
    if (!valid(port, pin) || port == 7U) {
        return false;
    }
    for (size_t i = 0; i < sizeof k_locked / sizeof k_locked[0]; i++) {
        if (k_locked[i].port == port && k_locked[i].pin == pin) {
            return false;
        }
    }
    return true;
}

/** @brief Tabloyu hazırlar. */
void pm_init(void)
{
    memset(s_tab, 0, sizeof s_tab);
    s_periph_count = 0;
    s_mutex = xSemaphoreCreateMutex();
}

/** @brief Pin sahibini döndürür. */
pm_owner_t pm_owner(uint32_t port, uint32_t pin)
{
    return valid(port, pin) ? s_tab[port][pin].owner : OWNER_NONE;
}

/**
 * @brief Pini sahiplenir.
 */
int pm_claim(uint32_t port, uint32_t pin, pm_owner_t owner)
{
    pm_entry_t *e;
    pm_periph_t *p;
    int rc = PM_OK;

    if (!valid(port, pin) || owner == OWNER_NONE) {
        return PM_ERR_ARG;
    }
    if (owner == OWNER_SCRIPT && !pm_is_allowed(port, pin)) {
        return PM_ERR_DENIED;
    }
    lock();
    e = &s_tab[port][pin];
    if (e->owner == owner) {
        rc = PM_OK;                         /* zaten sahibi */
    } else if (e->owner != OWNER_NONE) {
        rc = PM_ERR_BUSY;
    } else {
        e->saved.clock_was_on = port_clock_enable(port);
        snapshot(port, pin, &e->saved);
        e->saved_valid = true;

        p = find_periph(port, pin);
        if (p != NULL) {
            if (p->taken == 0U && p->deinit != NULL) {
                p->deinit();                /* HAL_xxx_DeInit */
            }
            p->taken |= (uint16_t)(1U << pin);
        }
        HAL_GPIO_DeInit(k_ports[port], 1UL << pin);
        port_clock_enable(port);            /* DeInit saati kapatmaz; emin olmak için */
        e->owner = owner;
    }
    unlock();
    return rc;
}

/** @brief Kilit altında tek pini bırakır ve geri yükler. */
static void release_locked(uint32_t port, uint32_t pin)
{
    pm_entry_t *e = &s_tab[port][pin];
    pm_periph_t *p = find_periph(port, pin);

    HAL_GPIO_DeInit(k_ports[port], 1UL << pin);
    if (e->saved_valid) {
        restore(port, &e->saved);
    }
    if (p != NULL) {
        p->taken &= (uint16_t)~(1U << pin);
        if (p->taken == 0U && p->reinit != NULL) {
            p->reinit();                    /* periferi yeniden başlat */
        }
    }
    e->owner = OWNER_NONE;
    e->saved_valid = false;
}

/** @brief Pini bırakır. */
int pm_release(uint32_t port, uint32_t pin, pm_owner_t owner)
{
    int rc = PM_OK;

    if (!valid(port, pin)) {
        return PM_ERR_ARG;
    }
    lock();
    if (s_tab[port][pin].owner != owner) {
        rc = PM_ERR_NOT_OWNER;
    } else {
        release_locked(port, pin);
    }
    unlock();
    return rc;
}

/** @brief "PB14" biçiminde ad üretir. */
void pm_pin_name(uint32_t port, uint32_t pin, char out[5])
{
    snprintf(out, 5, "P%c%u", (char)('A' + (port & 7U)), (unsigned)(pin & 15U));
}

/** @brief Sahibin tüm pinlerini bırakır ve listesini üretir. */
size_t pm_release_all(pm_owner_t owner, char *list, size_t cap)
{
    size_t n = 0, len = 0;

    if (list != NULL && cap > 0U) {
        list[0] = '\0';
    }
    lock();
    for (uint32_t port = 0; port < PM_PORT_COUNT; port++) {
        for (uint32_t pin = 0; pin < PM_PIN_COUNT; pin++) {
            if (s_tab[port][pin].owner != owner) {
                continue;
            }
            release_locked(port, pin);
            if (list != NULL && len + 7U < cap) {
                char name[5];
                pm_pin_name(port, pin, name);
                len += (size_t)snprintf(list + len, cap - len, "%s%s", n ? ", " : "", name);
            }
            n++;
        }
    }
    unlock();
    return n;
}

/** @brief Sistem pin işaretini değiştirir. */
int pm_set_system(uint32_t port, uint32_t pin, bool owned)
{
    pm_entry_t *e;
    int rc = PM_OK;

    if (!valid(port, pin)) {
        return PM_ERR_ARG;
    }
    lock();
    e = &s_tab[port][pin];
    if (e->owner == OWNER_SCRIPT) {
        rc = PM_ERR_BUSY;
    } else {
        e->owner = owned ? OWNER_SYSTEM : OWNER_NONE;
        e->saved_valid = false;
    }
    unlock();
    return rc;
}

/** @brief Periferi pin tablosuna kaydeder. */
int pm_register_periph(uint32_t port, uint16_t pin_mask, const char *name,
                       pm_periph_fn deinit, pm_periph_fn reinit)
{
    int rc = PM_OK;

    if (port >= PM_PORT_COUNT) {
        return PM_ERR_ARG;
    }
    lock();
    if (s_periph_count >= PM_MAX_PERIPHS) {
        rc = PM_ERR_ARG;
    } else {
        s_periphs[s_periph_count++] = (pm_periph_t){ port, pin_mask, 0, name, deinit, reinit };
    }
    unlock();
    return rc;
}

/** @brief Pin modunu ayarlar. */
int pm_mode(uint32_t port, uint32_t pin, pm_owner_t owner, pm_mode_t mode)
{
    GPIO_InitTypeDef init = {0};

    if (!valid(port, pin) || (uint32_t)mode > PM_MODE_INPUT_PD) {
        return PM_ERR_ARG;
    }
    if (pm_owner(port, pin) != owner) {
        return PM_ERR_NOT_OWNER;
    }
    init.Pin   = 1UL << pin;
    init.Speed = GPIO_SPEED_FREQ_LOW;
    switch (mode) {
    case PM_MODE_OUTPUT_PP: init.Mode = GPIO_MODE_OUTPUT_PP; init.Pull = GPIO_NOPULL;  break;
    case PM_MODE_INPUT_PU:  init.Mode = GPIO_MODE_INPUT;     init.Pull = GPIO_PULLUP;  break;
    case PM_MODE_INPUT_PD:  init.Mode = GPIO_MODE_INPUT;     init.Pull = GPIO_PULLDOWN; break;
    default:                init.Mode = GPIO_MODE_INPUT;     init.Pull = GPIO_NOPULL;  break;
    }
    HAL_GPIO_Init(k_ports[port], &init);
    return PM_OK;
}

/** @brief Pini verilen GPIO yapılandırmasıyla kurar. */
int pm_configure(uint32_t port, uint32_t pin, pm_owner_t owner,
                 uint32_t mode, uint32_t pull, uint32_t speed, uint32_t af)
{
    GPIO_InitTypeDef g = {0};

    if (!valid(port, pin)) {
        return PM_ERR_ARG;
    }
    if (pm_owner(port, pin) != owner) {
        return PM_ERR_NOT_OWNER;
    }
    g.Pin       = 1UL << pin;
    g.Mode      = mode;
    g.Pull      = pull;
    g.Speed     = speed;
    g.Alternate = af;
    HAL_GPIO_Init(k_ports[port], &g);
    return PM_OK;
}

/** @brief BSRR ile atomik yazma. */
int pm_write(uint32_t port, uint32_t pin, pm_owner_t owner, bool level)
{
    if (!valid(port, pin)) {
        return PM_ERR_ARG;
    }
    if (pm_owner(port, pin) != owner) {
        return PM_ERR_NOT_OWNER;
    }
    k_ports[port]->BSRR = level ? (1UL << pin) : (1UL << (pin + 16U));
    return PM_OK;
}

/** @brief ODR'deki duruma göre pini ters çevirir. */
int pm_toggle(uint32_t port, uint32_t pin, pm_owner_t owner)
{
    if (!valid(port, pin)) {
        return PM_ERR_ARG;
    }
    if (pm_owner(port, pin) != owner) {
        return PM_ERR_NOT_OWNER;
    }
    const bool high = ((k_ports[port]->ODR >> pin) & 1U) != 0U;
    k_ports[port]->BSRR = high ? (1UL << (pin + 16U)) : (1UL << pin);
    return PM_OK;
}

/** @brief IDR'den okuma. */
int pm_read(uint32_t port, uint32_t pin, pm_owner_t owner)
{
    if (!valid(port, pin)) {
        return PM_ERR_ARG;
    }
    if (pm_owner(port, pin) != owner) {
        return PM_ERR_NOT_OWNER;
    }
    return (int)((k_ports[port]->IDR >> pin) & 1U);
}
