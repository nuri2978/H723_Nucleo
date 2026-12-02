/**
 * @file    app_slot.c
 * @brief   Uygulama alanı: imaj doğrulama, başlatma, silme ve YMODEM ile güncelleme.
 *
 * Donanıma yalnızca port.h üzerinden erişir (flash, reset, atlama).
 */
#include "boot/app_slot.h"

#include <string.h>

#include "port.h"
#include "boot/crc32.h"

#define APP_HDR ((const app_header_t *)(PORT_APP_BASE + APP_HEADER_OFFSET))

/** @brief Vektör tablosundaki MSP ve Reset_Handler mantıklı mı? */
static bool vectors_ok(uint32_t size)
{
    const uint32_t sp = ((const uint32_t *)PORT_APP_BASE)[0];
    const uint32_t pc = ((const uint32_t *)PORT_APP_BASE)[1];

    return (sp & 3U) == 0U && sp >= 0x10000000UL && sp < 0x60000000UL &&   /* SRAM aralığı */
           (pc & 1U) == 1U && pc > PORT_APP_BASE && pc < PORT_APP_BASE + size;   /* Thumb */
}

/** @brief İmajın CRC32'si (başlıktaki crc alanı sıfır sayılarak). */
static uint32_t image_crc(uint32_t size)
{
    static const uint8_t zero[4] = { 0, 0, 0, 0 };
    const uint8_t *img = (const uint8_t *)PORT_APP_BASE;
    uint32_t crc = CRC32_INIT;

    crc = crc32_update(crc, img, APP_HEADER_CRC_OFFSET);
    crc = crc32_update(crc, zero, sizeof zero);
    crc = crc32_update(crc, img + APP_HEADER_CRC_OFFSET + 4U, size - APP_HEADER_CRC_OFFSET - 4U);
    return crc32_final(crc);
}

/** @brief Uygulama alanını denetler. */
app_state_t app_slot_check(app_info_t *info)
{
    const app_header_t *h = APP_HDR;
    app_info_t tmp;
    app_info_t *o = (info != NULL) ? info : &tmp;

    memset(o, 0, sizeof *o);
    if (((const uint32_t *)PORT_APP_BASE)[0] == 0xFFFFFFFFUL && h->magic == 0xFFFFFFFFUL) {
        o->state = APP_EMPTY;
        return o->state;
    }
    if (h->magic != APP_HEADER_MAGIC) {
        o->state = APP_BAD_HEADER;
        return o->state;
    }
    memcpy(o->version, h->version, sizeof h->version);
    o->version[sizeof h->version] = '\0';
    o->no_crc = (h->flags & APP_HDR_FLAG_NO_CRC) != 0U;
    o->size   = o->no_crc ? PORT_APP_SIZE : h->size;
    o->crc32  = h->crc32;
    if (o->size < APP_HEADER_OFFSET + sizeof *h || o->size > PORT_APP_SIZE) {
        o->state = APP_BAD_SIZE;
    } else if (!vectors_ok(o->size)) {
        o->state = APP_BAD_VECTORS;
    } else if (!o->no_crc && image_crc(o->size) != h->crc32) {
        o->state = APP_BAD_CRC;
    } else {
        o->state = APP_VALID;
    }
    return o->state;
}

/** @brief Durumun açıklaması. */
const char *app_state_str(app_state_t s)
{
    switch (s) {
    case APP_VALID:       return "Geçerli";
    case APP_EMPTY:       return "Yok (alan boş)";
    case APP_BAD_HEADER:  return "Başlık yok (imzasız imaj?)";
    case APP_BAD_SIZE:    return "Boyut hatalı";
    case APP_BAD_VECTORS: return "Vektör tablosu hatalı";
    case APP_BAD_CRC:     return "CRC hatalı (bozuk imaj)";
    default:              return "?";
    }
}

/** @brief Bayrağı okur ve temizler. */
static uint32_t take_request(void)
{
    const uint32_t req = BOOT_FLAG->req;
    const bool ok = (BOOT_FLAG->req_inv == ~req);

    BOOT_FLAG->req = 0;
    BOOT_FLAG->req_inv = 0;
    return ok ? req : 0U;
}

/** @brief Açılış kararı: atlama isteği varsa atlar. */
bool app_slot_early_boot(void)
{
    const uint32_t req = take_request();

    if (req == BOOT_REQ_JUMP && app_slot_check(NULL) == APP_VALID) {
        port_jump(PORT_APP_BASE);
    }
    return req == BOOT_REQ_STAY;
}

/** @brief Atlama isteğini yazıp reset atar (çevre birimleri temiz kalsın diye). */
void app_slot_start(void)
{
    BOOT_FLAG->req = BOOT_REQ_JUMP;
    BOOT_FLAG->req_inv = ~BOOT_REQ_JUMP;
    port_reset();
}

/** @brief Uygulama alanını siler. */
int app_slot_erase(void)
{
    return port_flash_erase(PORT_APP_BASE, PORT_APP_SIZE);
}

/* ======================================================================== */
/*  YMODEM ile güncelleme                                                     */
/* ======================================================================== */

/** @brief YMODEM: bayt oku. */
static int ym_getc(void *ctx, uint32_t timeout_ms)
{
    return ((const app_slot_io_t *)ctx)->getc(timeout_ms);
}

/** @brief YMODEM: bayt gönder. */
static void ym_putc(void *ctx, uint8_t c)
{
    ((const app_slot_io_t *)ctx)->putc(c);
}

/** @brief YMODEM: dosya boyutu alana sığıyor mu? */
static int ym_begin(void *ctx, const char *name, uint32_t size)
{
    (void)ctx;
    (void)name;
    return (size > APP_HEADER_OFFSET && size <= PORT_APP_SIZE) ? 0 : -1;
}

/**
 * @brief YMODEM: bloğu doğrudan flash'a yazar. Başlığı içeren blokta magic denetlenir;
 *        imzasız ya da yanlış dosya (ör. .hex) erkenden reddedilir.
 */
static int ym_write(void *ctx, uint32_t offset, const uint8_t *data, uint32_t len)
{
    (void)ctx;
    if (offset <= APP_HEADER_OFFSET && offset + len >= APP_HEADER_OFFSET + 4U) {
        uint32_t magic;

        memcpy(&magic, data + (APP_HEADER_OFFSET - offset), sizeof magic);
        if (magic != APP_HEADER_MAGIC) {
            return -1;
        }
    }
    if ((offset % PORT_FLASH_WRITE_UNIT) != 0U || offset + len > PORT_APP_SIZE) {
        return -1;
    }
    return port_flash_write(PORT_APP_BASE + offset, data, len) == 0 ? 0 : -1;
}

/** @brief YMODEM ile alır (alan önceden silinmiş olmalı) ve doğrular. */
bool app_slot_update(const app_slot_io_t *io, uint32_t start_timeout_s, app_info_t *info, ym_result_t *err)
{
    const ym_io_t yio = { ym_getc, ym_putc, ym_begin, ym_write, (void *)io };
    ym_file_t file;

    *err = ymodem_receive(&yio, start_timeout_s, &file);
    return app_slot_check(info) == APP_VALID && *err == YM_OK;
}
