/**
 * @file    flash_onchip.c
 * @brief   Register seviyesinde flash sürücüsü (ITCM'de çalışan kritik bölüm).
 */
#include "flash_onchip.h"

#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "stm32h7xx_hal.h"

#include "port_config.h"

#define ITCM_FUNC __attribute__((section(".itcm_text"), noinline, long_call))

#define FLASH_ERR_MASK      (FLASH_FLAG_ALL_ERRORS_BANK1 & 0x0FFF0000UL)
#define FLASH_PSIZE_X64     (3UL << FLASH_CR_PSIZE_Pos)

/**
 * @brief ITCM: flash meşgul bayrakları temizlenene kadar bekler.
 *        Flash'tan hiçbir şey okumaz (sabitler register/immediate).
 * @return SR1'deki hata bitleri (0 = başarılı)
 */
ITCM_FUNC static uint32_t itcm_wait_idle(void)
{
    while ((FLASH->SR1 & (FLASH_SR_QW | FLASH_SR_BSY)) != 0U) {
    }
    return FLASH->SR1 & FLASH_ERR_MASK;
}

/**
 * @brief ITCM: tek sektör silme dizisi.
 */
ITCM_FUNC static uint32_t itcm_erase(uint32_t sector)
{
    uint32_t err;

    FLASH->CR1 = FLASH_PSIZE_X64 | FLASH_CR_SER | (sector << FLASH_CR_SNB_Pos);
    FLASH->CR1 |= FLASH_CR_START;
    __DSB();
    err = itcm_wait_idle();
    FLASH->CR1 = 0;
    return err;
}

/**
 * @brief ITCM: 8 x 32 bit (bir flash kelimesi) yazar.
 */
ITCM_FUNC static uint32_t itcm_program_word(volatile uint32_t *dst, const uint32_t *src)
{
    uint32_t err;

    FLASH->CR1 = FLASH_PSIZE_X64 | FLASH_CR_PG;
    __ISB();
    __DSB();
    for (uint32_t i = 0; i < FLASH_WORD_SIZE / 4U; i++) {
        dst[i] = src[i];
    }
    __ISB();
    __DSB();
    err = itcm_wait_idle();
    FLASH->CR1 = 0;
    return err;
}

/**
 * @brief Flash kontrol register'larının kilidini açar ve eski hataları temizler.
 */
static void flash_unlock(void)
{
    if ((FLASH->CR1 & FLASH_CR_LOCK) != 0U) {
        FLASH->KEYR1 = FLASH_KEY1;
        FLASH->KEYR1 = FLASH_KEY2;
    }
    FLASH->CCR1 = FLASH_ERR_MASK | FLASH_CCR_CLR_EOP;
}

/** @brief Flash kontrol register'larını kilitler. */
static void flash_lock(void)
{
    FLASH->CR1 |= FLASH_CR_LOCK;
}

/**
 * @brief Kesmeler kapalıyken geçen süreyi RTOS ve HAL tick'lerine ekler.
 * @param start_cycles İşlem başındaki DWT->CYCCNT
 */
static void catch_up_ticks(uint32_t start_cycles)
{
    uint32_t ms = (DWT->CYCCNT - start_cycles) / (SystemCoreClock / 1000U);

    if (ms > 0U) {
        uwTick += ms;
        if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
            (void)xTaskCatchUpTicks(ms);
        }
    }
}

/**
 * @brief Adres yazılabilir bölgede mi? Bootloader'ın kendi alanı korunur;
 *        uygulama ve depolama alanlarına yazılabilir.
 */
static int in_storage(uint32_t addr, size_t len)
{
    const uint32_t lo = PORT_FLASH_BASE + PORT_BL_SIZE;
    const uint32_t hi = PORT_FLASH_BASE + PORT_FLASH_SIZE;

    return addr >= lo && len <= hi - lo && addr - lo <= (hi - lo) - len;
}

/**
 * @brief Sektörü siler; cache'teki eski içeriği geçersiz kılar.
 */
int flash_erase_sector(uint32_t addr)
{
    uint32_t err, t0, primask;

    if (!in_storage(addr, FLASH_SECTOR_SIZE) || (addr % FLASH_SECTOR_SIZE) != 0U) {
        return -1;
    }
    flash_unlock();
    t0 = DWT->CYCCNT;
    primask = __get_PRIMASK();
    __disable_irq();
    err = itcm_erase((addr - FLASH_BANK1_BASE) / FLASH_SECTOR_SIZE);
    __set_PRIMASK(primask);
    catch_up_ticks(t0);
    flash_lock();

    SCB_InvalidateDCache_by_Addr((uint32_t *)addr, (int32_t)FLASH_SECTOR_SIZE);
    return err == 0U ? 0 : -2;
}

/**
 * @brief Veriyi 32 baytlık kelimeler halinde yazar ve doğrular.
 */
int flash_program(uint32_t addr, const uint8_t *data, size_t len)
{
    uint32_t word[FLASH_WORD_SIZE / 4U];
    uint32_t err = 0;
    const uint32_t start = addr;
    const size_t total = len;

    if (!in_storage(addr, len) || (addr % FLASH_WORD_SIZE) != 0U) {
        return -1;
    }
    flash_unlock();
    while (len > 0U && err == 0U) {
        size_t n = len < FLASH_WORD_SIZE ? len : FLASH_WORD_SIZE;
        uint32_t t0 = DWT->CYCCNT;
        uint32_t primask;

        memset(word, 0xFF, sizeof word);
        memcpy(word, data, n);
        primask = __get_PRIMASK();
        __disable_irq();
        err = itcm_program_word((volatile uint32_t *)addr, word);
        __set_PRIMASK(primask);
        catch_up_ticks(t0);

        addr += FLASH_WORD_SIZE;
        data += n;
        len  -= n;
    }
    flash_lock();

    SCB_InvalidateDCache_by_Addr((uint32_t *)(start & ~31UL),
                                 (int32_t)(((total + 31U) & ~31UL) + 32U));
    if (err != 0U) {
        return -2;
    }
    return memcmp((const void *)start, data - total, total) == 0 ? 0 : -3;
}
