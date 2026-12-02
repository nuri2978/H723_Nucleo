/**
 * @file    bl_main.c
 * @brief   H723 bootloader: imaj doğrulama, menü, YMODEM ile uygulama güncelleme.
 *
 * Açılış kararı:
 *   - Uygulamadan güncelleme isteği (SRAM4 bayrağı)  -> menü
 *   - Uygulama geçersiz (başlık/CRC/vektörler)        -> menü
 *   - 500 ms içinde 'u' tuşuna basıldı                 -> menü
 *   - aksi halde                                       -> uygulamaya atla
 *
 * Flash yalnızca sektör 1-4'e (uygulama) yazılır; bootloader (sektör 0) ve
 * kalıcı depolama (sektör 5-7) hiçbir koşulda silinmez.
 */
#include <stdbool.h>
#include <string.h>

#include "stm32h7xx_hal.h"

#include "app_header.h"
#include "bl_hw.h"
#include "crc32.h"
#include "ymodem.h"

#define BL_VERSION           "v1.0.0"
#define BL_ENTER_WINDOW_MS   500U
#define BL_YMODEM_START_S    60U
#define FLASH_WORD           32U

/** @brief Flash'a yazma durumu (YMODEM callback bağlamı). */
typedef struct {
    uint8_t  word[FLASH_WORD];      /* eksik flash kelimesi tamponu */
    uint32_t word_addr;             /* tampondaki kelimenin adresi */
    uint32_t erased_mask;           /* silinmiş sektörler (bit = sektör) */
    uint32_t size;
    bool     word_dirty;
} flash_writer_t;

/* ======================================================================== */
/*  İmaj doğrulama                                                            */
/* ======================================================================== */

/**
 * @brief Uygulama imajını doğrular.
 * @param[out] why Geçersizse sebep
 */
static bool app_valid(const app_header_t **out, const char **why)
{
    const app_header_t *h = (const app_header_t *)(APP_FLASH_BASE + APP_HEADER_OFFSET);
    const uint32_t sp = *(const uint32_t *)APP_FLASH_BASE;
    const uint32_t pc = *(const uint32_t *)(APP_FLASH_BASE + 4U);
    const uint8_t zero[4] = { 0, 0, 0, 0 };
    uint32_t crc;

    *out = h;
    if (h->magic != APP_HEADER_MAGIC) {
        *why = "başlık yok";
        return false;
    }
    if (h->size < APP_HEADER_OFFSET + sizeof *h || h->size > APP_FLASH_MAX_SIZE) {
        *why = "boyut geçersiz";
        return false;
    }
    if ((sp & 0xFFF00000UL) != 0x20000000UL && (sp & 0xFFF00000UL) != 0x24000000UL) {
        *why = "stack işaretçisi geçersiz";
        return false;
    }
    if (pc < APP_FLASH_BASE || pc >= APP_FLASH_BASE + h->size) {
        *why = "reset vektörü geçersiz";
        return false;
    }
    if ((h->flags & APP_HDR_FLAG_NO_CRC) == 0U) {
        crc = crc32_update(CRC32_INIT, (const void *)APP_FLASH_BASE, APP_HEADER_CRC_OFFSET);
        crc = crc32_update(crc, zero, sizeof zero);
        crc = crc32_update(crc, (const void *)(APP_FLASH_BASE + APP_HEADER_CRC_OFFSET + 4U),
                           h->size - APP_HEADER_CRC_OFFSET - 4U);
        if (crc32_final(crc) != h->crc32) {
            *why = "CRC hatası";
            return false;
        }
    }
    *why = NULL;
    return true;
}

/** @brief Uygulama durumunu yazar. */
static void print_app_info(void)
{
    const app_header_t *h;
    const char *why;

    if (app_valid(&h, &why)) {
        char ver[sizeof h->version + 1];
        memcpy(ver, h->version, sizeof h->version);
        ver[sizeof h->version] = '\0';
        bl_printf("Uygulama: %s, %lu B%s\n", ver, (unsigned long)h->size,
                  (h->flags & APP_HDR_FLAG_NO_CRC) ? " (debug, CRC'siz)" : ", CRC OK");
    } else {
        bl_printf("Uygulama: GEÇERSİZ (%s)\n", why);
    }
}

/* ======================================================================== */
/*  YMODEM -> flash                                                           */
/* ======================================================================== */

/** @brief Kelime tamponunu flash'a yazar. */
static bool flush_word(flash_writer_t *w)
{
    if (!w->word_dirty) {
        return true;
    }
    w->word_dirty = false;
    return bl_flash_write_word(w->word_addr, w->word);
}

/** @brief Adresin sektörünü gerekiyorsa siler (tembel silme). */
static bool ensure_erased(flash_writer_t *w, uint32_t addr)
{
    const uint32_t sector = (addr - BL_FLASH_BASE) / FLASH_SECTOR_SIZE;

    if ((w->erased_mask & (1UL << sector)) != 0U) {
        return true;
    }
    bl_led_toggle();
    if (!bl_flash_erase_sector(sector)) {
        return false;
    }
    w->erased_mask |= 1UL << sector;
    return true;
}

/** @brief YMODEM başlık callback'i: boyut kontrolü. */
static int ym_begin(void *ctx, const char *name, uint32_t size)
{
    flash_writer_t *w = ctx;

    (void)name;
    if (size < APP_HEADER_OFFSET + sizeof(app_header_t) || size > APP_FLASH_MAX_SIZE) {
        return -1;
    }
    memset(w, 0, sizeof *w);
    w->size = size;
    return 0;
}

/** @brief YMODEM veri callback'i: 32 baytlık kelimeler halinde yazar. */
static int ym_write(void *ctx, uint32_t offset, const uint8_t *data, uint32_t len)
{
    flash_writer_t *w = ctx;

    for (uint32_t i = 0; i < len; i++) {
        const uint32_t addr = APP_FLASH_BASE + offset + i;
        const uint32_t word_addr = addr & ~(FLASH_WORD - 1U);

        if (w->word_dirty && word_addr != w->word_addr && !flush_word(w)) {
            return -1;
        }
        if (!w->word_dirty) {
            if (!ensure_erased(w, word_addr)) {
                return -1;
            }
            memset(w->word, 0xFF, sizeof w->word);
            w->word_addr  = word_addr;
            w->word_dirty = true;
        }
        w->word[addr - word_addr] = data[i];
    }
    return 0;
}

/** @brief ymodem.c için UART okuma köprüsü. */
static int ym_getc(void *ctx, uint32_t timeout_ms)
{
    (void)ctx;
    return bl_uart_getc(timeout_ms);
}

/** @brief ymodem.c için UART yazma köprüsü. */
static void ym_putc(void *ctx, uint8_t c)
{
    (void)ctx;
    bl_uart_putc(c);
}

/**
 * @brief YMODEM oturumu yürütür ve yeni imajı doğrular.
 * @return İmaj geçerliyse true
 */
static bool do_update(void)
{
    static flash_writer_t w;
    const ym_io_t io = { ym_getc, ym_putc, ym_begin, ym_write, &w };
    const app_header_t *h;
    const char *why;
    ym_file_t f;
    ym_result_t r;

    bl_puts("YMODEM ile h723_fw_app.bin gönderin (iptal: Ctrl+X birkaç kez)...\n");
    r = ymodem_receive(&io, BL_YMODEM_START_S, &f);
    if (r == YM_OK && !flush_word(&w)) {
        r = YM_ERR_WRITE;
    }
    HAL_Delay(500);                       /* göndericinin terminali bırakması için */
    while (bl_uart_getc(50U) >= 0) {
    }
    if (r != YM_OK) {
        bl_printf("\nYükleme başarısız: %s\n", ymodem_result_str(r));
        return false;
    }
    bl_printf("\n%s alındı (%lu B)\n", f.name, (unsigned long)f.received);
    if (!app_valid(&h, &why)) {
        bl_printf("Yeni imaj geçersiz: %s\n", why);
        return false;
    }
    return true;
}

/* ======================================================================== */
/*  Açılış ve menü                                                            */
/* ======================================================================== */

/** @brief Uygulamadan gelen güncelleme isteğini okur ve temizler (SRAM4 hep saatli). */
static bool take_boot_flag(void)
{
    bool req;

    req = BOOT_FLAG->magic == BOOT_FLAG_MAGIC && BOOT_FLAG->magic_inv == ~BOOT_FLAG_MAGIC;
    BOOT_FLAG->magic = 0;
    BOOT_FLAG->magic_inv = 0;
    return req;
}

/** @brief Açılışta kısa süre 'u' tuşunu bekler. */
static bool user_requested(void)
{
    bl_puts("Bootloader menüsü için 'u' tuşuna basın...\n");
    const uint32_t t0 = HAL_GetTick();
    while ((HAL_GetTick() - t0) < BL_ENTER_WINDOW_MS) {
        int c = bl_uart_getc(10U);
        if (c == 'u' || c == 'U') {
            return true;
        }
    }
    return false;
}

/** @brief Uygulama geçerliyse başlatır. */
static void boot_app(void)
{
    const app_header_t *h;
    const char *why;

    if (!app_valid(&h, &why)) {
        bl_printf("Başlatılamaz: %s\n", why);
        return;
    }
    bl_puts("Uygulama başlatılıyor...\n");
    bl_jump_to_app(APP_FLASH_BASE);
}

/** @brief Etkileşimli menü (dönmez). */
static void menu(void)
{
    for (;;) {
        bl_puts("\n[y] YMODEM ile yükle  [b] uygulamayı başlat  [i] bilgi  [r] reset\n> ");
        int c;
        do {
            c = bl_uart_getc(500U);
            if (c < 0) {
                bl_led_toggle();
            }
        } while (c < 0);
        bl_printf("%c\n", (char)c);

        switch (c) {
        case 'y': case 'Y':
            if (do_update()) {
                print_app_info();
                boot_app();
            }
            break;
        case 'b': case 'B':
            boot_app();
            break;
        case 'i': case 'I':
            print_app_info();
            break;
        case 'r': case 'R':
            NVIC_SystemReset();
            break;
        default:
            break;
        }
    }
}

/** @brief Bootloader giriş noktası. */
int main(void)
{
    const app_header_t *h;
    const char *why;
    bool stay;

    /* Reset sebebini, HAL_RCC_DeInit silmeden önce uygulamaya aktar. */
    BOOT_FLAG->rsr       = RCC->RSR;
    BOOT_FLAG->rsr_magic = BOOT_RSR_MAGIC;

    bl_hw_init();
    bl_puts("\n\nH723 bootloader " BL_VERSION "\n");
    print_app_info();

    stay = take_boot_flag();
    if (stay) {
        bl_puts("Uygulamadan güncelleme isteği alındı\n");
    } else if (!app_valid(&h, &why)) {
        stay = true;
    } else {
        stay = user_requested();
    }
    if (!stay) {
        boot_app();
    }
    menu();
}
