/**
 * @file    ymodem.h
 * @brief   YMODEM (CRC-16, 128/1024 baytlık bloklar) alıcısı.
 *
 * Donanımdan bağımsızdır: karakter G/Ç'si ve veri yazımı callback'lerle verilir,
 * böylece PC'de simüle edilmiş bir gönderici ile test edilebilir.
 * Tek dosya alınır; batch'teki diğer dosyalar reddedilir.
 */
#ifndef YMODEM_H
#define YMODEM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define YM_SOH   0x01
#define YM_STX   0x02
#define YM_EOT   0x04
#define YM_ACK   0x06
#define YM_NAK   0x15
#define YM_CAN   0x18
#define YM_CRC_C 0x43   /* 'C' */

#define YM_NAME_MAX 64

/** @brief Sonuç kodları. */
typedef enum {
    YM_OK = 0,
    YM_ERR_TIMEOUT,     /* gönderici başlamadı / yanıt vermedi */
    YM_ERR_CANCELLED,   /* gönderici CAN gönderdi */
    YM_ERR_PROTOCOL,    /* sıra dışı blok, çok fazla hata */
    YM_ERR_SIZE,        /* dosya boyutu kabul edilmedi */
    YM_ERR_WRITE        /* yazma callback'i başarısız */
} ym_result_t;

/** @brief Alıcının dış dünya bağlantıları. */
typedef struct {
    /** Bir bayt okur; zaman aşımında -1. */
    int  (*getc)(void *ctx, uint32_t timeout_ms);
    /** Bir bayt gönderir. */
    void (*putc)(void *ctx, uint8_t c);
    /** Dosya başlığı geldi: boyutu kabul ediyorsa 0, aksi halde <0. */
    int  (*begin)(void *ctx, const char *name, uint32_t size);
    /** offset'ten itibaren veri yazar (yalnızca dosya boyutu kadar); hata <0. */
    int  (*write)(void *ctx, uint32_t offset, const uint8_t *data, uint32_t len);
    void *ctx;
} ym_io_t;

/** @brief Alınan dosyanın bilgisi. */
typedef struct {
    char     name[YM_NAME_MAX];
    uint32_t size;
    uint32_t received;
} ym_file_t;

/**
 * @brief Bir YMODEM oturumunu baştan sona yürütür.
 * @param start_timeout_s Göndericinin başlaması için beklenecek süre (sn)
 */
ym_result_t ymodem_receive(const ym_io_t *io, uint32_t start_timeout_s, ym_file_t *file);

/** @brief Sonuç kodunun Türkçe açıklaması. */
const char *ymodem_result_str(ym_result_t r);

#endif /* YMODEM_H */
