/**
 * @file    test_ymodem.c
 * @brief   YMODEM alıcısı + CRC testleri. Gönderici, alıcının ACK/NAK/'C'
 *          yanıtlarına göre davranan bir simülatördür.
 */
#include <stdlib.h>

#include "test_main.h"
#include "boot/crc32.h"
#include "boot/ymodem.h"

#define MAX_PKTS 16

/** @brief Simüle edilen gönderici. */
typedef struct {
    uint8_t  pkt[MAX_PKTS][1029];
    size_t   pkt_len[MAX_PKTS];
    int      count, cur;
    size_t   pos;               /* yüklü paketin okunan baytı */
    bool     loaded;
    int      corrupt_index;     /* bu paketin ilk gönderimi bozulur */
    bool     corrupted;
    int      naks, cans;
    uint8_t  out[8192];         /* alıcıya yazılan dosya */
    uint32_t size_seen;
    int      begin_rc;
} sim_t;

/** @brief Paketi gönderime hazırlar. */
static void load(sim_t *s, int i)
{
    s->cur = i;
    s->pos = 0;
    s->loaded = (i < s->count);
}

/** @brief Alıcının okuduğu bayt (paket bittiyse zaman aşımı). */
static int sim_getc(void *ctx, uint32_t t)
{
    sim_t *s = ctx;
    (void)t;
    if (!s->loaded || s->pos >= s->pkt_len[s->cur]) {
        return -1;
    }
    uint8_t c = s->pkt[s->cur][s->pos];
    if (s->cur == s->corrupt_index && !s->corrupted && s->pos == 10) {
        c ^= 0xFF;                               /* ilk gönderimde bir bayt boz */
    }
    if (++s->pos == s->pkt_len[s->cur] && s->cur == s->corrupt_index) {
        s->corrupted = true;
    }
    return c;
}

/** @brief Alıcının yanıtına göre göndericiyi ilerletir. */
static void sim_putc(void *ctx, uint8_t c)
{
    sim_t *s = ctx;

    if (c == YM_CRC_C && s->cur < 0) {
        load(s, 0);
    } else if (c == YM_ACK) {
        load(s, s->cur + 1);
    } else if (c == YM_NAK) {
        s->naks++;
        load(s, s->cur);
    } else if (c == YM_CAN) {
        s->cans++;
    }
}

/** @brief Dosya başlığı callback'i. */
static int sim_begin(void *ctx, const char *name, uint32_t size)
{
    sim_t *s = ctx;
    (void)name;
    s->size_seen = size;
    return s->begin_rc;
}

/** @brief Veri yazma callback'i. */
static int sim_write(void *ctx, uint32_t off, const uint8_t *d, uint32_t n)
{
    sim_t *s = ctx;
    memcpy(s->out + off, d, n);
    return 0;
}

/** @brief SOH/STX paketi oluşturur. */
static void add_block(sim_t *s, uint8_t blk, const uint8_t *data, size_t n, size_t sz)
{
    uint8_t *p = s->pkt[s->count];
    uint16_t crc;

    p[0] = (sz == 128) ? YM_SOH : YM_STX;
    p[1] = blk;
    p[2] = (uint8_t)~blk;
    memset(p + 3, 0x1A, sz);
    memcpy(p + 3, data, n);
    crc = crc16_xmodem(p + 3, sz);
    p[3 + sz] = (uint8_t)(crc >> 8);
    p[4 + sz] = (uint8_t)crc;
    s->pkt_len[s->count++] = sz + 5;
}

/** @brief Tek baytlık paket (EOT). */
static void add_byte(sim_t *s, uint8_t b)
{
    s->pkt[s->count][0] = b;
    s->pkt_len[s->count++] = 1;
}

/** @brief Bir dosyanın tam YMODEM akışını hazırlar. */
static void build_session(sim_t *s, const uint8_t *file, size_t len)
{
    char hdr[128] = {0};
    int n = snprintf(hdr, sizeof hdr, "h723_fw_app.bin");
    uint8_t blk = 1;

    snprintf(hdr + n + 1, sizeof hdr - (size_t)n - 1, "%zu 0", len);
    memset(s, 0, sizeof *s);
    s->cur = -1;
    s->corrupt_index = -1;
    add_block(s, 0, (const uint8_t *)hdr, sizeof hdr, 128);
    for (size_t off = 0; off < len; off += 1024, blk++) {
        size_t chunk = len - off < 1024 ? len - off : 1024;
        add_block(s, blk, file + off, chunk, chunk <= 128 ? 128 : 1024);
    }
    add_byte(s, YM_EOT);
    memset(hdr, 0, sizeof hdr);
    add_block(s, 0, (const uint8_t *)hdr, sizeof hdr, 128);
}

/** @brief CRC vektörleri. */
static void test_crc(void)
{
    CHECK(crc32_final(crc32_update(CRC32_INIT, "123456789", 9)) == 0xCBF43926UL);
    CHECK(crc16_xmodem((const uint8_t *)"123456789", 9) == 0x31C3U);
}

/** @brief Bozuk paket dahil başarılı aktarım ve boyut reddi. */
static void test_transfer(void)
{
    static sim_t s;
    static uint8_t file[3000];
    ym_io_t io = { sim_getc, sim_putc, sim_begin, sim_write, &s };
    ym_file_t f;

    for (size_t i = 0; i < sizeof file; i++) file[i] = (uint8_t)(i * 7 + 3);

    build_session(&s, file, sizeof file);
    s.corrupt_index = 2;                         /* 2. veri bloğu bir kez bozuk */
    CHECK(ymodem_receive(&io, 3, &f) == YM_OK);
    CHECK(f.size == sizeof file && f.received == sizeof file);
    CHECK(memcmp(s.out, file, sizeof file) == 0);
    CHECK_STR(f.name, "h723_fw_app.bin");
    CHECK(s.naks == 2);                          /* bozuk blok + ilk EOT */
    CHECK(s.cans == 0);

    build_session(&s, file, 100);                /* 128 baytlık tek blok */
    CHECK(ymodem_receive(&io, 3, &f) == YM_OK && f.received == 100);

    build_session(&s, file, sizeof file);
    s.begin_rc = -1;                             /* boyut reddi */
    CHECK(ymodem_receive(&io, 3, &f) == YM_ERR_SIZE);
    CHECK(s.cans == 2);

    memset(&s, 0, sizeof s);                     /* gönderici hiç başlamaz */
    s.cur = -1;
    CHECK(ymodem_receive(&io, 2, &f) == YM_ERR_TIMEOUT);
}

/** @brief Test giriş noktası. */
int main(void)
{
    test_crc();
    test_transfer();
    return TEST_RESULT();
}
