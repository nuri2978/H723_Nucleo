/**
 * @file    console_cmds.c
 * @brief   Ek terminal komutları: script yönetimi (yazma, yükleme, çalıştırma,
 *          canlı çıktı), kullanıcı/rol yönetimi ve pin haritası.
 *
 * UART demo derlemesinde (H723_UART_ONLY) web arayüzünün tüm işlevleri bu
 * komutlarla terminalden yapılır.
 */
#include "sys/console_cmds.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "auth/perm.h"
#include "auth/user_db.h"
#include "gpio/pin_manager.h"
#include "script/script_host.h"
#include "script/script_log.h"
#include "script/script_store.h"
#include "sys/clock.h"
#include "sys/log.h"
#include "util/sha256.h"

#if H723_UART_ONLY
#include "ymodem.h"
#endif

#define CODE_IDLE_MS     (5U * 60U * 1000U)  /* kod girişinde en uzun sessizlik */
#define FOLLOW_POLL_MS   50U
#define LOG_TAIL_DEFAULT 20U
#define YM_START_S       60U

/* ANSI renkleri (Tera Term, PuTTY, minicom destekler) */
#define C_RED    "\x1b[31m"
#define C_CYAN   "\x1b[36m"
#define C_DIM    "\x1b[2m"
#define C_RESET  "\x1b[0m"

/* ======================================================================== */
/*  Yardımcılar                                                               */
/* ======================================================================== */

/**
 * @brief Argümanı id ya da script adı olarak çözer.
 */
static bool resolve_script(const char *arg, int32_t *id)
{
    char *end;
    long v = strtol(arg, &end, 10);

    if (*end == '\0' && v > 0) {
        *id = (int32_t)v;
        return true;
    }
    return script_store_find_by_name(arg, id);
}

/**
 * @brief Argümanı çözüp meta verisini getirir; bulunamazsa mesaj yazar.
 */
static bool get_script(const char *arg, script_meta_t *meta)
{
    int32_t id;

    if (!resolve_script(arg, &id) || !script_store_get(id, meta)) {
        console_printf("Script bulunamadı: %s\n", arg);
        return false;
    }
    return true;
}

/**
 * @brief Script'in kaynak kodunu heap'ten ayrılan buffer'a okur.
 * @return Buffer (vPortFree ile bırakılmalı) ya da NULL
 */
static char *load_src(const script_meta_t *m)
{
    char *buf = pvPortMalloc(m->src_size + 1U);
    size_t off = 0;
    int n;

    if (buf == NULL) {
        console_printf("Bellek yetersiz\n");
        return NULL;
    }
    while (off < m->src_size &&
           (n = script_store_read_src(m->id, off, buf + off, m->src_size - off)) > 0) {
        off += (size_t)n;
    }
    buf[off] = '\0';
    return buf;
}

/**
 * @brief Script'i kaynak kodu değiştirmeden yeni açıklama/autorun ile kaydeder
 *        (terminal komutu ve menü ortak kullanır).
 */
app_err_t console_script_resave(const script_meta_t *m, const char *desc, bool autorun)
{
    char *src = pvPortMalloc(m->src_size + 1U);
    size_t off = 0;
    int32_t out_id;
    int n;
    app_err_t err;

    if (src == NULL) {
        return APP_ERR(500, "Bellek yetersiz");
    }
    while (off < m->src_size &&
           (n = script_store_read_src(m->id, off, src + off, m->src_size - off)) > 0) {
        off += (size_t)n;
    }
    err = script_store_save(m->id, m->name, desc, src, off, autorun, &out_id);
    vPortFree(src);
    return err;
}

/** @brief Meta değişikliğini kaydedip sonucu terminale yazar. */
static void resave_meta(const script_meta_t *m, const char *desc, bool autorun)
{
    const app_err_t err = console_script_resave(m, desc, autorun);

    console_printf("%s\n", app_ok(err) ? "Kaydedildi" : err.msg);
}

/** @brief Log sınıfının ANSI rengi. */
static const char *class_color(uint8_t cls)
{
    switch (cls) {
    case LOG_ERROR:  return C_RED;
    case LOG_SYSTEM: return C_CYAN;
    default:         return "";
    }
}

/**
 * @brief since'ten sonraki script çıktısı satırlarını terminale yazar.
 * @return Yazılan satır sayısı
 */
static unsigned print_new_lines(uint32_t *since)
{
    script_log_line_t line;
    unsigned n = 0;

    while (script_log_next(since, &line)) {
        console_printf("%s%s%s\n", class_color(line.cls), line.text, C_RESET);
        n++;
    }
    return n;
}

/** @brief Script şu an çalışıyor mu? */
static bool script_running(void)
{
    script_status_t st;

    script_engine_status(&st);
    return st.running;
}

/**
 * @brief Çalışan script'in çıktısını canlı izler.
 *        Ctrl+C script'i durdurur, 'q' izlemeyi bırakır (script arka planda sürer).
 */
static void follow_output(uint32_t since)
{
    console_printf(C_DIM "-- canlı çıktı: Ctrl+C = durdur, q = izlemeyi bırak --" C_RESET "\n");
    for (;;) {
        const bool running = script_running();      /* önce durum, sonra satırlar: son satır kaçmaz */
        const int c = log_getc(FOLLOW_POLL_MS);

        print_new_lines(&since);
        if (!running) {
            break;
        }
        if (c == 0x03) {
            script_engine_stop();
            console_printf(C_DIM "-- durdurma isteği gönderildi --" C_RESET "\n");
        } else if (c == 'q' || c == 'Q') {
            console_printf(C_DIM "-- izleme bırakıldı, script arka planda çalışıyor ('script follow') --"
                           C_RESET "\n");
            return;
        }
    }
    console_printf(C_DIM "-- script bitti --" C_RESET "\n");
}

/* ======================================================================== */
/*  Kod girişi (terminalden yazma / yapıştırma)                               */
/* ======================================================================== */

/**
 * @brief Terminalden çok satırlı kaynak kod okur. Tek başına "." satırı girişi
 *        bitirir, Ctrl+C iptal eder. UTF-8 ve TAB korunur.
 * @param[out] out_len Kod uzunluğu
 * @return Heap'te kod buffer'ı (vPortFree ile bırakılmalı); iptal/hata NULL
 */
static char *read_code(size_t *out_len)
{
    char *buf = pvPortMalloc(SCRIPT_SRC_MAX + 1U);
    size_t len = 0, line_start = 0;
    unsigned line_chars = 0, lines = 0;     /* line_chars: bu satırda yazılan (sığmayanlar dahil) */
    bool prev_cr = false, overflow = false, line_is_dot = false;

    if (buf == NULL) {
        console_printf("Bellek yetersiz\n");
        return NULL;
    }
    console_printf(C_DIM "Kodu yazın veya yapıştırın. Bitirmek için yeni satıra tek başına '.' "
                   "yazıp Enter, iptal için Ctrl+C." C_RESET "\n");
    for (;;) {
        const int c = log_getc(CODE_IDLE_MS);

        if (c < 0) {
            console_printf("\nZaman aşımı, iptal edildi\n");
            break;
        }
        if (c == 0x03) {
            console_printf("^C\nİptal edildi\n");
            break;
        }
        if (c == '\n' && prev_cr) {          /* CRLF'in LF'i */
            prev_cr = false;
            continue;
        }
        prev_cr = (c == '\r');
        if (c == '\r' || c == '\n') {
            console_printf("\n");
            if (line_chars == 1U && line_is_dot) {
                if (overflow) {
                    console_printf("Kod 16 KB sınırını aştı, kaydedilmedi\n");
                    break;
                }
                len = line_start;                /* "." satırı koda dahil değil */
                buf[len] = '\0';
                *out_len = len;
                console_printf(C_DIM "%u satır, %u bayt alındı" C_RESET "\n", lines, (unsigned)len);
                return buf;
            }
            if (len < SCRIPT_SRC_MAX) {
                buf[len++] = '\n';
            } else {
                overflow = true;
            }
            line_start = len;
            line_chars = 0;
            lines++;
            continue;
        }
        if (c == 0x08 || c == 0x7F) {           /* backspace: yalnızca bu satırda */
            if (len > line_start) {
                do {                            /* UTF-8 karakterin tüm baytlarını sil */
                    len--;
                } while (len > line_start && ((unsigned char)buf[len] & 0xC0U) == 0x80U);
                line_chars = (unsigned)(len - line_start);
                line_is_dot = (line_chars == 1U && buf[line_start] == '.');
                console_printf("\b \b");
            }
            continue;
        }
        if (c == '\t' || c >= 0x20) {
            const char ch = (char)c;
            if (line_chars == 0U) {
                line_is_dot = (ch == '.');
            }
            line_chars++;
            if (len < SCRIPT_SRC_MAX) {
                buf[len++] = ch;
            } else {
                overflow = true;
            }
            log_write_raw(&ch, 1);
        }
    }
    vPortFree(buf);
    return NULL;
}

/* ======================================================================== */
/*  YMODEM ile script yükleme                                                 */
/* ======================================================================== */

#if H723_UART_ONLY
/** @brief YMODEM alım bağlamı: dosya RAM'e alınır, sonra store'a yazılır. */
typedef struct {
    char    *buf;
    uint32_t size;
} ym_ctx_t;

/** @brief YMODEM: konsoldan bayt okur. */
static int ym_getc(void *ctx, uint32_t timeout_ms)
{
    (void)ctx;
    return log_getc(timeout_ms);
}

/** @brief YMODEM: konsola bayt yazar. */
static void ym_putc(void *ctx, uint8_t c)
{
    (void)ctx;
    log_write_raw((const char *)&c, 1);
}

/** @brief YMODEM: dosya başlığı; boyutu kontrol edip buffer ayırır. */
static int ym_begin(void *ctx, const char *name, uint32_t size)
{
    ym_ctx_t *y = ctx;

    (void)name;
    if (size == 0U || size > SCRIPT_SRC_MAX || y->buf != NULL) {
        return -1;
    }
    y->buf = pvPortMalloc(size + 1U);
    y->size = size;
    return (y->buf != NULL) ? 0 : -1;
}

/** @brief YMODEM: veri bloğunu buffer'a kopyalar. */
static int ym_write(void *ctx, uint32_t offset, const uint8_t *data, uint32_t len)
{
    ym_ctx_t *y = ctx;

    if (y->buf == NULL || offset + len > y->size) {
        return -1;
    }
    memcpy(y->buf + offset, data, len);
    return 0;
}

/**
 * @brief Dosya adından ("blink.lua") geçerli bir script adı ("blink") üretir.
 */
static void name_from_file(const char *file, char *out, size_t cap)
{
    size_t n = 0;

    for (const char *p = file; *p != '\0' && *p != '.' && n + 1U < cap; p++) {
        const char c = *p;
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                        c == '_' || c == '-';
        out[n++] = ok ? c : '_';
    }
    out[n] = '\0';
}

/**
 * @brief script upload [ad]: YMODEM ile .lua dosyası alır; aynı adlı script varsa
 *        kodunu değiştirir, yoksa yeni script oluşturur.
 */
static void script_upload(const char *name_arg)
{
    ym_ctx_t y = { NULL, 0 };
    const ym_io_t io = { ym_getc, ym_putc, ym_begin, ym_write, &y };
    ym_file_t file;
    ym_result_t r;
    const bool was_quiet = log_is_quiet();      /* menüden çağrıldıysa log zaten susturulmuş */
    char name[SCRIPT_NAME_MAX + 1];
    script_meta_t meta;
    int32_t id = -1, out_id;
    app_err_t err;

    console_printf("YMODEM ile .lua dosyasını gönderin (Tera Term: Dosya > Aktarım > YMODEM > Gönder).\n"
                   "%u sn bekleniyor, iptal için birkaç kez Ctrl+X...\n", YM_START_S);
    vTaskDelay(pdMS_TO_TICKS(50));
    log_set_quiet(true);
    log_rx_flush();
    r = ymodem_receive(&io, YM_START_S, &file);
    vTaskDelay(pdMS_TO_TICKS(500));                 /* göndericinin son baytları */
    log_rx_flush();
    log_set_quiet(was_quiet);

    if (r != YM_OK) {
        console_printf("\nYükleme başarısız: %s\n", ymodem_result_str(r));
        vPortFree(y.buf);
        return;
    }
    if (name_arg != NULL) {
        snprintf(name, sizeof name, "%s", name_arg);
    } else {
        name_from_file(file.name, name, sizeof name);
    }
    meta.desc[0] = '\0';
    meta.autorun = false;
    if (resolve_script(name, &id) && script_store_get(id, &meta)) {
        console_printf("\n'%s' mevcut, kodu güncelleniyor\n", name);
    } else {
        id = -1;
        meta.desc[0] = '\0';
        meta.autorun = false;
    }
    err = script_store_save(id, name, meta.desc, y.buf, y.size, meta.autorun, &out_id);
    vPortFree(y.buf);
    if (app_ok(err)) {
        console_printf("\n'%s' kaydedildi (#%ld, %lu bayt). Çalıştırmak için: script run %s\n", name,
                       (long)out_id, (unsigned long)file.size, name);
    } else {
        console_printf("\nKaydedilemedi: %s\n", err.msg);
    }
}
#endif /* H723_UART_ONLY */

/* ======================================================================== */
/*  script komutu                                                             */
/* ======================================================================== */

/** @brief Tek script satırını yazar. */
static bool list_cb(const script_meta_t *m, void *ctx)
{
    const script_status_t *st = ctx;
    char updated[20];

    clock_format(m->updated, updated, sizeof updated);
    console_printf("%3ld  %-20s %6lu B  %-16s %s%s%s\n", (long)m->id, m->name, (unsigned long)m->src_size,
                   updated, m->autorun ? "[autorun] " : "",
                   (st->running && st->id == m->id) ? "[çalışıyor] " : "", m->desc);
    return true;
}

/** @brief script list */
static void script_list(void)
{
    script_status_t st;

    script_engine_status(&st);
    console_printf("  #  %-20s %8s  %-16s %s\n", "AD", "BOYUT", "GÜNCELLEME", "DURUM / AÇIKLAMA");
    if (script_store_foreach(list_cb, &st) == 0U) {
        console_printf("Kayıtlı script yok ('script new <ad>' ile oluşturun)\n");
    }
}

/** @brief script show <id|ad>: kodu satır numaralarıyla yazar. */
static void script_show(const char *arg)
{
    script_meta_t m;
    char *src;
    unsigned no = 1;

    if (!get_script(arg, &m) || (src = load_src(&m)) == NULL) {
        return;
    }
    console_printf(C_DIM "-- #%ld %s (%lu bayt)%s%s --" C_RESET "\n", (long)m.id, m.name,
                   (unsigned long)m.src_size, m.desc[0] != '\0' ? ": " : "", m.desc);
    for (char *line = src; *line != '\0' || line == src;) {
        char *nl = strchr(line, '\n');
        if (nl != NULL) {
            *nl = '\0';
        }
        console_printf(C_DIM "%3u|" C_RESET " %s\n", no++, line);
        if (nl == NULL) {
            break;
        }
        line = nl + 1;
        if (*line == '\0') {
            break;
        }
    }
    vPortFree(src);
}

/**
 * @brief script new <ad> | edit <id|ad>: kodu terminalden alıp kaydeder.
 */
static void script_write(const char *arg, bool is_new)
{
    script_meta_t m;
    int32_t out_id;
    size_t len = 0;
    char *src;
    app_err_t err;

    if (is_new) {
        int32_t tmp;
        if (!script_name_valid(arg)) {
            console_printf("Geçersiz ad (harf, rakam, _ -; en fazla 24)\n");
            return;
        }
        if (script_store_find_by_name(arg, &tmp)) {
            console_printf("'%s' zaten var; kodunu değiştirmek için 'script edit %s'\n", arg, arg);
            return;
        }
        memset(&m, 0, sizeof m);
        m.id = -1;
        snprintf(m.name, sizeof m.name, "%s", arg);
    } else {
        if (!get_script(arg, &m)) {
            return;
        }
        console_printf("'%s' kodu baştan girilecek (mevcut kod: 'script show %s').\n", m.name, m.name);
    }
    src = read_code(&len);
    if (src == NULL) {
        return;
    }
    err = script_store_save(m.id, m.name, m.desc, src, len, m.autorun, &out_id);
    vPortFree(src);
    if (app_ok(err)) {
        console_printf("Kaydedildi (#%ld). Çalıştırmak için: script run %s\n", (long)out_id, m.name);
    } else {
        console_printf("Kaydedilemedi: %s\n", err.msg);
    }
}

/** @brief script run <id|ad>: başlatır ve çıktıyı canlı izler. */
static void script_run(const char *arg)
{
    int32_t id;
    uint32_t since = script_log_seq();
    app_err_t err;

    if (!resolve_script(arg, &id)) {
        console_printf("Script bulunamadı: %s\n", arg);
        return;
    }
    err = script_engine_run(id);
    if (!app_ok(err)) {
        print_new_lines(&since);
        console_printf(C_RED "%s" C_RESET "\n", err.msg);
        return;
    }
    follow_output(since);
}

/** @brief script del <id|ad>: onay alıp siler. */
static void script_del(const char *arg)
{
    script_meta_t m;
    script_status_t st;
    char ans[8];
    app_err_t err;

    if (!get_script(arg, &m)) {
        return;
    }
    script_engine_status(&st);
    if (st.running && st.id == m.id) {
        console_printf("Çalışan script silinemez ('script stop')\n");
        return;
    }
    console_printf("'%s' silinsin mi? (e/h): ", m.name);
    if (console_read_line(ans, sizeof ans, false, 30000U) <= 0 || (ans[0] != 'e' && ans[0] != 'E')) {
        console_printf("İptal edildi\n");
        return;
    }
    err = script_store_delete(m.id);
    console_printf("%s\n", app_ok(err) ? "Silindi" : err.msg);
}

/** @brief script log [n]: son n satır çıktı. */
static void script_log_tail(const char *arg)
{
    const long want = (arg != NULL) ? strtol(arg, NULL, 10) : (long)LOG_TAIL_DEFAULT;
    const uint32_t seq = script_log_seq();
    const uint32_t n = (want > 0 && want <= (long)SCRIPT_LOG_LINES) ? (uint32_t)want : LOG_TAIL_DEFAULT;
    uint32_t since = (seq > n) ? seq - n : 0U;

    if (print_new_lines(&since) == 0U) {
        console_printf("Çıktı yok\n");
    }
}

/** @brief Argv'nin from'dan itibaren kalanını boşlukla birleştirir. */
static void join_args(int argc, char **argv, int from, char *out, size_t cap)
{
    size_t n = 0;

    out[0] = '\0';
    for (int i = from; i < argc && n < cap; i++) {
        n += (size_t)snprintf(out + n, cap - n, "%s%s", (i > from) ? " " : "", argv[i]);
    }
}

/** @brief script komutunun kullanım özeti (satır satır; console_printf 256 bayt sınırı). */
static void script_usage(void)
{
    static const char *const k_lines[] = {
        "script list                 kayıtlı script'ler",
        "script show <ad>            kodu satır numaralarıyla göster",
        "script new <ad>             yeni script: kodu yaz/yapıştır, '.' ile bitir",
        "script edit <ad>            kodu baştan gir",
#if H723_UART_ONLY
        "script upload [ad]          .lua dosyasını YMODEM ile yükle",
#endif
        "script desc <ad> <metin>    açıklama",
        "script autorun <ad> on|off  açılışta otomatik çalıştır",
        "script del <ad>             sil",
        "script run <ad>             çalıştır ve çıktıyı canlı izle",
        "script follow               çalışan script'in çıktısını izle",
        "script stop | status        durdur / durum",
        "script log [n]              son n satır çıktı (varsayılan 20)",
    };

    for (size_t i = 0; i < sizeof k_lines / sizeof k_lines[0]; i++) {
        console_printf("  %s\n", k_lines[i]);
    }
}

/**
 * @brief script <alt komut> ...: alt komuta göre yetki denetler ve çalıştırır.
 */
static void cmd_script(int argc, char **argv)
{
    const char *sub = (argc >= 2) ? argv[1] : "";
    const char *arg = (argc >= 3) ? argv[2] : NULL;
    script_meta_t m;
    script_status_t st;

    if (strcmp(sub, "list") == 0) {
        script_list();
    } else if (strcmp(sub, "show") == 0 && arg != NULL) {
        script_show(arg);
    } else if ((strcmp(sub, "new") == 0 || strcmp(sub, "edit") == 0) && arg != NULL) {
        if (console_require(PERM_SCRIPT_EDIT)) {
            script_write(arg, sub[0] == 'n');
        }
#if H723_UART_ONLY
    } else if (strcmp(sub, "upload") == 0) {
        if (console_require(PERM_SCRIPT_EDIT)) {
            script_upload(arg);
        }
#endif
    } else if (strcmp(sub, "desc") == 0 && arg != NULL) {
        char desc[SCRIPT_DESC_BYTES + 1];
        if (console_require(PERM_SCRIPT_EDIT) && get_script(arg, &m)) {
            join_args(argc, argv, 3, desc, sizeof desc);
            resave_meta(&m, desc, m.autorun);
        }
    } else if (strcmp(sub, "autorun") == 0 && argc == 4 &&
               (strcmp(argv[3], "on") == 0 || strcmp(argv[3], "off") == 0)) {
        if (console_require(PERM_SCRIPT_EDIT) && get_script(arg, &m)) {
            resave_meta(&m, m.desc, strcmp(argv[3], "on") == 0);
        }
    } else if (strcmp(sub, "del") == 0 && arg != NULL) {
        if (console_require(PERM_SCRIPT_EDIT)) {
            script_del(arg);
        }
    } else if (strcmp(sub, "run") == 0 && arg != NULL) {
        if (console_require(PERM_SCRIPT_RUN)) {
            script_run(arg);
        }
    } else if (strcmp(sub, "follow") == 0) {
        if (script_running()) {
            uint32_t seq = script_log_seq();
            follow_output(seq > 5U ? seq - 5U : 0U);    /* son birkaç satırla başla */
        } else {
            console_printf("Çalışan script yok\n");
        }
    } else if (strcmp(sub, "stop") == 0) {
        if (console_require(PERM_SCRIPT_RUN)) {
            script_engine_stop();
            console_printf("Durdurma isteği gönderildi\n");
        }
    } else if (strcmp(sub, "status") == 0) {
        script_engine_status(&st);
        if (st.running) {
            console_printf("Çalışıyor: #%ld %s (%lu sn)\n", (long)st.id, st.name, (unsigned long)st.elapsed_s);
        } else {
            console_printf("Boşta\n");
        }
    } else if (strcmp(sub, "log") == 0) {
        script_log_tail(arg);
    } else {
        script_usage();
    }
}

/* ======================================================================== */
/*  Kullanıcı ve rol yönetimi                                                 */
/* ======================================================================== */

/**
 * @brief Gizli şifreyi iki kez sorar.
 * @return Şifreler eşleşiyorsa true (çağıran secure_zero ile temizlemeli)
 */
static bool ask_new_pass(char *p1, char *p2, size_t cap)
{
    console_printf("Şifre (en az %u karakter): ", USER_PASS_MIN);
    if (console_read_line(p1, cap, true, 60000U) < 0) {
        return false;
    }
    console_printf("Şifre (tekrar): ");
    if (console_read_line(p2, cap, true, 60000U) < 0) {
        return false;
    }
    if (strcmp(p1, p2) != 0) {
        console_printf("Şifreler eşleşmiyor\n");
        return false;
    }
    return true;
}

/** @brief user list */
static void user_list(void)
{
    user_info_t u[USER_MAX_COUNT];
    const size_t n = userdb_list(u, USER_MAX_COUNT);
    char last[20];

    console_printf("%-16s %-9s %s\n", "KULLANICI", "ROL", "SON GİRİŞ");
    for (size_t i = 0; i < n; i++) {
        clock_format(u[i].last_login, last, sizeof last);
        console_printf("%-16s %-9s %s\n", u[i].name, u[i].role, last);
    }
}

/**
 * @brief user list | add <ad> <rol> | del <ad> | role <ad> <rol> | passwd <ad>
 */
static void cmd_user(int argc, char **argv)
{
    const char *sub = (argc >= 2) ? argv[1] : "";
    char p1[USER_PASS_MAX + 2], p2[USER_PASS_MAX + 2];
    app_err_t err;

    if (strcmp(sub, "list") == 0) {
        user_list();
        return;
    }
    if (strcmp(sub, "add") == 0 && argc == 4) {
        if (!ask_new_pass(p1, p2, sizeof p1)) {
            goto out;
        }
        err = userdb_add(argv[2], p1, argv[3]);
        console_printf("%s\n", app_ok(err) ? "Kullanıcı eklendi" : err.msg);
    } else if (strcmp(sub, "del") == 0 && argc == 3) {
        err = userdb_delete(argv[2], console_user());
        console_printf("%s\n", app_ok(err) ? "Kullanıcı silindi" : err.msg);
    } else if (strcmp(sub, "role") == 0 && argc == 4) {
        err = userdb_set_role(argv[2], argv[3]);
        console_printf("%s\n", app_ok(err) ? "Rol değiştirildi" : err.msg);
    } else if (strcmp(sub, "passwd") == 0 && argc == 3) {
        user_info_t info;
        if (!userdb_get(argv[2], &info)) {
            console_printf("Kullanıcı bulunamadı\n");
            return;
        }
        if (!ask_new_pass(p1, p2, sizeof p1)) {
            goto out;
        }
        err = userdb_set_pass(argv[2], p1);
        console_printf("%s\n", app_ok(err) ? "Şifre değiştirildi" : err.msg);
    } else {
        console_printf("  user list\n  user add <ad> <admin|operator|viewer>\n  user del <ad>\n"
                       "  user role <ad> <rol>\n  user passwd <ad>\n");
        return;
    }
out:
    secure_zero(p1, sizeof p1);
    secure_zero(p2, sizeof p2);
}

/**
 * @brief "dash,script_view" biçimindeki listeyi yetki maskesine çevirir.
 *        "-" boş maske demektir.
 * @return Listede bilinmeyen yetki varsa false
 */
static bool parse_perms(char *list, perm_mask_t *out)
{
    char *save = NULL;

    *out = 0;
    if (strcmp(list, "-") == 0) {
        return true;
    }
    for (char *t = strtok_r(list, ",", &save); t != NULL; t = strtok_r(NULL, ",", &save)) {
        const perm_mask_t p = perm_from_name(t);
        if (p == 0U) {
            console_printf("Bilinmeyen yetki: %s\n", t);
            return false;
        }
        *out |= p;
    }
    return true;
}

/**
 * @brief roles: rol/yetki tablosu.  roles set <rol> <yetki,yetki|->: yetkileri ayarlar.
 */
static void cmd_roles(int argc, char **argv)
{
    perm_mask_t perms[ROLE_COUNT];

    for (unsigned r = 0; r < ROLE_COUNT; r++) {
        perms[r] = userdb_role_perms(userdb_role_name(r));
    }
    if (argc == 4 && strcmp(argv[1], "set") == 0) {
        unsigned r;
        for (r = 0; r < ROLE_COUNT && strcmp(userdb_role_name(r), argv[2]) != 0; r++) { }
        if (r == ROLE_COUNT || r == 0U) {
            console_printf("%s\n", r == 0U ? "admin rolü her zaman tüm yetkilere sahiptir" : "Bilinmeyen rol");
            return;
        }
        if (!parse_perms(argv[3], &perms[r])) {
            return;
        }
        app_err_t err = userdb_set_role_perms(perms);
        console_printf("%s\n", app_ok(err) ? "Yetkiler kaydedildi" : err.msg);
        return;
    }
    if (argc != 1) {
        console_printf("Kullanım: roles | roles set <operator|viewer> <yetki,yetki|->\n");
        return;
    }
    console_printf("%-10s", "ROL");
    for (unsigned p = 0; p < PERM_COUNT; p++) {
        console_printf(" %-11s", perm_name(p));
    }
    console_printf("\n");
    for (unsigned r = 0; r < ROLE_COUNT; r++) {
        console_printf("%-10s", userdb_role_name(r));
        for (unsigned p = 0; p < PERM_COUNT; p++) {
            console_printf(" %-11s", (perms[r] & (1U << p)) != 0U ? "  x" : "  -");
        }
        console_printf("\n");
    }
}

/* ======================================================================== */
/*  Pin haritası                                                              */
/* ======================================================================== */

/**
 * @brief pins: tüm portların pin durumunu tablo olarak gösterir.
 */
static void cmd_pins(int argc, char **argv)
{
    (void)argc; (void)argv;
    console_printf("     0  1  2  3  4  5  6  7  8  9 10 11 12 13 14 15\n");
    for (uint32_t port = 0; port < PM_PORT_COUNT; port++) {
        console_printf("P%c ", (char)('A' + port));
        for (uint32_t pin = 0; pin < PM_PIN_COUNT; pin++) {
            const char *sym;
            if (!pm_is_allowed(port, pin)) {
                sym = C_RED "K" C_RESET;
            } else {
                switch (pm_owner(port, pin)) {
                case OWNER_SCRIPT: sym = C_CYAN "S" C_RESET; break;
                case OWNER_SYSTEM: sym = "Y"; break;
                default:           sym = C_DIM "." C_RESET; break;
                }
            }
            console_printf("  %s", sym);
        }
        console_printf("\n");
    }
    console_printf(". serbest   S script kullanıyor   Y sistem (ör. heartbeat LED)   "
                   "K kilitli (firmware/config/script_pins.h)\n");
}

const console_cmd_t g_console_ext[] = {
    { "script", PERM_SCRIPT_VIEW, "script ...              script yönetimi ('script' ile ayrıntı)", cmd_script },
    { "pins",   PERM_SCRIPT_VIEW, "pins                    pin haritası (serbest/kilitli/kullanımda)", cmd_pins },
    { "user",   PERM_USERS,       "user ...                kullanıcı yönetimi ('user' ile ayrıntı)", cmd_user },
    { "roles",  PERM_USERS,       "roles [set <rol> <yetkiler>] rol yetkileri", cmd_roles },
};

const size_t g_console_ext_count = sizeof g_console_ext / sizeof g_console_ext[0];
