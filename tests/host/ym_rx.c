/**
 * @file    ym_rx.c
 * @brief   Test yardımcısı: bootloader'ın YMODEM alıcısını stdin/stdout üzerinden
 *          çalıştırır ve alınan dosyayı argv[1]'e yazar (tools/ymodem_send.py testi).
 */
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "boot/ymodem.h"

static unsigned char s_buf[1024 * 1024];

/** @brief stdin'den zaman aşımlı bayt okur. */
static int rx_getc(void *ctx, uint32_t timeout_ms)
{
    struct pollfd p = { 0, POLLIN, 0 };
    unsigned char c;

    (void)ctx;
    if (poll(&p, 1, (int)timeout_ms) <= 0 || read(0, &c, 1) != 1) {
        return -1;
    }
    return c;
}

/** @brief stdout'a bayt yazar. */
static void rx_putc(void *ctx, uint8_t c)
{
    (void)ctx;
    if (write(1, &c, 1) != 1) {
        exit(3);
    }
}

/** @brief Boyut sınırı. */
static int rx_begin(void *ctx, const char *name, uint32_t size)
{
    (void)ctx; (void)name;
    return size <= sizeof s_buf ? 0 : -1;
}

/** @brief Veriyi belleğe kopyalar. */
static int rx_write(void *ctx, uint32_t off, const uint8_t *d, uint32_t n)
{
    (void)ctx;
    memcpy(s_buf + off, d, n);
    return 0;
}

/** @brief Tek oturum alır, dosyayı yazar; çıkış kodu = ym_result_t. */
int main(int argc, char **argv)
{
    const ym_io_t io = { rx_getc, rx_putc, rx_begin, rx_write, NULL };
    ym_file_t f;
    ym_result_t r;
    FILE *out;

    if (argc != 2) {
        return 2;
    }
    r = ymodem_receive(&io, 10, &f);
    if (r == YM_OK && (out = fopen(argv[1], "wb")) != NULL) {
        fwrite(s_buf, 1, f.size, out);
        fclose(out);
    }
    return (int)r;
}
