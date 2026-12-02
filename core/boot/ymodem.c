/**
 * @file    ymodem.c
 * @brief   YMODEM alıcı durum makinesi.
 *
 * Akış:
 *   alıcı 'C' -> blok 0 (ad + boyut) -> ACK, 'C'
 *   veri blokları -> ACK (tekrar eden blok da ACK'lenir)
 *   EOT -> NAK, EOT -> ACK, 'C' -> boş blok 0 -> ACK  (oturum biter)
 */
#include "boot/ymodem.h"

#include <stdlib.h>
#include <string.h>

#include "boot/crc32.h"

#define YM_BYTE_TIMEOUT_MS   1000U
#define YM_BLOCK_TIMEOUT_MS  10000U
#define YM_MAX_ERRORS        10U

/** @brief Bir paketin okunma sonucu. */
typedef enum {
    PKT_DATA,       /* geçerli veri paketi */
    PKT_EOT,
    PKT_CAN,
    PKT_TIMEOUT,
    PKT_BAD         /* bozuk paket (CRC, blok no) */
} pkt_kind_t;

/** @brief Okunan paket. */
typedef struct {
    uint8_t  block;
    uint16_t len;
    uint8_t  data[1024];
} ym_packet_t;

static ym_packet_t s_pkt;

/** @brief Gönderici tarafındaki çöp baytları temizler (NAK öncesi). */
static void purge(const ym_io_t *io)
{
    while (io->getc(io->ctx, 50U) >= 0) {
    }
}

/** @brief İki CAN göndererek oturumu iptal eder. */
static void cancel(const ym_io_t *io)
{
    io->putc(io->ctx, YM_CAN);
    io->putc(io->ctx, YM_CAN);
}

/**
 * @brief Bir paket okur ve doğrular.
 * @param first_timeout_ms İlk bayt için bekleme süresi
 */
static pkt_kind_t read_packet(const ym_io_t *io, uint32_t first_timeout_ms)
{
    int c = io->getc(io->ctx, first_timeout_ms);
    uint8_t hdr[2], crc[2];

    if (c < 0) {
        return PKT_TIMEOUT;
    }
    if (c == YM_EOT) {
        return PKT_EOT;
    }
    if (c == YM_CAN) {
        return (io->getc(io->ctx, YM_BYTE_TIMEOUT_MS) == YM_CAN) ? PKT_CAN : PKT_BAD;
    }
    if (c != YM_SOH && c != YM_STX) {
        return PKT_BAD;
    }
    s_pkt.len = (c == YM_SOH) ? 128U : 1024U;

    for (int i = 0; i < 2; i++) {
        if ((c = io->getc(io->ctx, YM_BYTE_TIMEOUT_MS)) < 0) {
            return PKT_BAD;
        }
        hdr[i] = (uint8_t)c;
    }
    for (uint16_t i = 0; i < s_pkt.len; i++) {
        if ((c = io->getc(io->ctx, YM_BYTE_TIMEOUT_MS)) < 0) {
            return PKT_BAD;
        }
        s_pkt.data[i] = (uint8_t)c;
    }
    for (int i = 0; i < 2; i++) {
        if ((c = io->getc(io->ctx, YM_BYTE_TIMEOUT_MS)) < 0) {
            return PKT_BAD;
        }
        crc[i] = (uint8_t)c;
    }
    if ((uint8_t)(hdr[0] ^ hdr[1]) != 0xFFU ||
        crc16_xmodem(s_pkt.data, s_pkt.len) != (uint16_t)((crc[0] << 8) | crc[1])) {
        return PKT_BAD;
    }
    s_pkt.block = hdr[0];
    return PKT_DATA;
}

/**
 * @brief Blok 0'ı ayrıştırır: "ad\0boyut ..." biçimi.
 * @return Dosya bloğuysa true, boş (oturum sonu) bloksa false
 */
static bool parse_header(ym_file_t *f)
{
    const char *name = (const char *)s_pkt.data;
    size_t n;

    if (s_pkt.data[0] == 0U) {
        return false;
    }
    n = strnlen(name, YM_NAME_MAX - 1U);
    memcpy(f->name, name, n);
    f->name[n] = '\0';
    n = strnlen(name, s_pkt.len - 1U);
    f->size = (uint32_t)strtoul(name + n + 1U, NULL, 10);
    f->received = 0;
    return true;
}

/**
 * @brief Göndericinin başlamasını bekler: 1 sn aralıkla 'C' gönderir.
 */
static pkt_kind_t wait_start(const ym_io_t *io, uint32_t seconds)
{
    for (uint32_t i = 0; i < seconds; i++) {
        io->putc(io->ctx, YM_CRC_C);
        pkt_kind_t k = read_packet(io, 1000U);
        if (k != PKT_TIMEOUT) {
            return k;
        }
    }
    return PKT_TIMEOUT;
}

/**
 * @brief Veri aşaması: blokları yazar, EOT'leri işler.
 */
static ym_result_t receive_data(const ym_io_t *io, ym_file_t *f)
{
    uint8_t expected = 1;
    uint32_t errors = 0;
    bool eot_seen = false;

    for (;;) {
        pkt_kind_t k = read_packet(io, YM_BLOCK_TIMEOUT_MS);

        switch (k) {
        case PKT_CAN:
            return YM_ERR_CANCELLED;
        case PKT_EOT:
            if (!eot_seen) {
                eot_seen = true;
                io->putc(io->ctx, YM_NAK);    /* ilk EOT'yi doğrulat */
                continue;
            }
            io->putc(io->ctx, YM_ACK);
            return YM_OK;
        case PKT_DATA:
            if (s_pkt.block == expected) {
                uint32_t left = (f->size > f->received) ? f->size - f->received : 0U;
                uint32_t n = s_pkt.len < left ? s_pkt.len : left;
                if (n > 0U && io->write(io->ctx, f->received, s_pkt.data, n) < 0) {
                    cancel(io);
                    return YM_ERR_WRITE;
                }
                f->received += n;
                expected++;
                errors = 0;
                io->putc(io->ctx, YM_ACK);
            } else if (s_pkt.block == (uint8_t)(expected - 1U)) {
                io->putc(io->ctx, YM_ACK);    /* tekrar gönderilen blok */
            } else {
                cancel(io);
                return YM_ERR_PROTOCOL;
            }
            eot_seen = false;
            continue;
        default:
            break;
        }
        if (++errors > YM_MAX_ERRORS) {
            cancel(io);
            return (k == PKT_TIMEOUT) ? YM_ERR_TIMEOUT : YM_ERR_PROTOCOL;
        }
        purge(io);
        io->putc(io->ctx, YM_NAK);
    }
}

/**
 * @brief Oturum sonundaki boş blok 0'ı bekler (gelmezse de başarı sayılır).
 */
static void finish_batch(const ym_io_t *io)
{
    for (uint32_t i = 0; i < 3U; i++) {
        io->putc(io->ctx, YM_CRC_C);
        pkt_kind_t k = read_packet(io, YM_BYTE_TIMEOUT_MS);
        if (k == PKT_DATA && s_pkt.block == 0U) {
            io->putc(io->ctx, YM_ACK);
            if (s_pkt.data[0] != 0U) {
                cancel(io);             /* ikinci dosya kabul edilmez */
            }
            return;
        }
        if (k == PKT_TIMEOUT || k == PKT_CAN) {
            return;
        }
    }
}

/** @brief YMODEM oturumu. */
ym_result_t ymodem_receive(const ym_io_t *io, uint32_t start_timeout_s, ym_file_t *file)
{
    pkt_kind_t k;
    uint32_t errors = 0;
    ym_result_t r;

    memset(file, 0, sizeof *file);
    k = wait_start(io, start_timeout_s);
    for (;;) {
        if (k == PKT_TIMEOUT) {
            return YM_ERR_TIMEOUT;
        }
        if (k == PKT_CAN) {
            return YM_ERR_CANCELLED;
        }
        if (k == PKT_DATA && s_pkt.block == 0U) {
            break;
        }
        if (++errors > YM_MAX_ERRORS) {
            cancel(io);
            return YM_ERR_PROTOCOL;
        }
        purge(io);
        io->putc(io->ctx, YM_NAK);
        k = read_packet(io, YM_BLOCK_TIMEOUT_MS);
    }

    if (!parse_header(file)) {
        io->putc(io->ctx, YM_ACK);
        return YM_ERR_CANCELLED;        /* boş batch */
    }
    if (io->begin(io->ctx, file->name, file->size) < 0) {
        cancel(io);
        return YM_ERR_SIZE;
    }
    io->putc(io->ctx, YM_ACK);
    io->putc(io->ctx, YM_CRC_C);

    r = receive_data(io, file);
    if (r != YM_OK) {
        return r;
    }
    finish_batch(io);
    return (file->received == file->size) ? YM_OK : YM_ERR_PROTOCOL;
}

/** @brief Açıklama metni. */
const char *ymodem_result_str(ym_result_t r)
{
    switch (r) {
    case YM_OK:            return "tamam";
    case YM_ERR_TIMEOUT:   return "zaman aşımı";
    case YM_ERR_CANCELLED: return "gönderici iptal etti";
    case YM_ERR_PROTOCOL:  return "protokol hatası";
    case YM_ERR_SIZE:      return "dosya boyutu geçersiz";
    default:               return "flash yazma hatası";
    }
}
