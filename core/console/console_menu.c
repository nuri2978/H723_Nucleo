/**
 * @file    console_menu.c
 * @brief   BIOS tarzı, sekmeli tam ekran terminal menüsü.
 *
 * Ekran düzeni (80x23):
 *   1      başlık çubuğu
 *   2      sekmeler
 *   3      ayraç
 *   4..20  sol: öğeler (54 sütun)  |  sağ: seçili öğenin yardımı (22 sütun)
 *          (geniş sayfalarda gövde tüm satırı kullanır: görevler, günlük, script çıktısı)
 *   21     ayraç
 *   22     durum mesajı
 *   23     tuş yardımı
 *
 * Yetki: kullanıcının yetkisi olmayan sekmeler ve öğeler hiç gösterilmez
 * (tab_t.perm ve sayfa oluşturucularındaki has() denetimleri).
 *
 * Tüm sayfalar canlıdır: her sekmenin kendi yenileme aralığı vardır ve sayfa
 * her turda yeniden oluşturulur; satır önbelleği sayesinde terminale yalnızca
 * değişen satırlar gönderilir. Script çıktısı da menünün içinde canlı izlenir.
 */
#include "console/console_menu.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "port.h"
#include "auth/perm.h"
#include "auth/user_db.h"
#include "boot/app_slot.h"
#include "gpio/pin_manager.h"
#include "script/script_host.h"
#include "script/script_log.h"
#include "script/script_store.h"
#include "sys/clock.h"
#include "console/console.h"
#include "console/console_cmds.h"
#include "console/console_editor.h"
#include "console/console_ui.h"
#include "sys/factory_reset.h"
#include "sys/heartbeat.h"
#include "sys/log.h"
#include "sys/monitor.h"
#include "util/sha256.h"
#include "util/timeconv.h"

#define BODY_TOP     4U
#define BODY_ROWS    17U
#define LEFT_W       54U
#define HELP_W       22U
#define ITEM_TEXT    480U
#define ITEM_HELP    240U
#define LIVE_MS      100U                  /* canlı script çıktısı / günlük yoklama aralığı */
#define LIVE_LINES   (BODY_ROWS - 1U)
#define IDLE_MS      (30U * 60U * 1000U)

/** @brief Öğe türü. */
typedef enum {
    IT_TEXT = 0,    /* bilgi satırı (seçilemez) */
    IT_HEAD,        /* bölüm başlığı (seçilemez) */
    IT_ACT          /* Enter ile çalışan öğe */
} item_kind_t;

typedef void (*item_fn)(int32_t arg);

/** @brief Sayfa öğesi. */
typedef struct {
    item_kind_t kind;
    item_fn     fn;
    int32_t     arg;
    char        text[ITEM_TEXT];
    char        help[ITEM_HELP];
} item_t;

/** @brief Sekme tanımı. */
typedef struct {
    const char *name;
    void      (*build)(void);
    const char *help;           /* öğe yardımı yoksa gösterilen */
    uint32_t    refresh_ms;     /* canlı yenileme aralığı */
    bool        wide;           /* gövde tüm satırı kullanır (yardım sütunu yok) */
    perm_mask_t perm;           /* bu yetkilerden biri yoksa sekme gizli (0: herkes) */
} tab_t;

static item_t      s_items[BODY_ROWS];
static size_t      s_n;
static unsigned    s_tab;
static int         s_sel = -1;
static bool        s_exit;
static menu_exit_t s_exit_code;
static char        s_status[96];
static bool        s_status_err;
static bool        s_wide;                  /* çizilen sayfa geniş mi? */

/** @brief Kullanıcılar sekmesinde öğe -> kullanıcı eşlemesi. */
static user_info_t s_users[USER_MAX_COUNT];
static size_t      s_user_count;

/* ======================================================================== */
/*  Yardımcılar                                                               */
/* ======================================================================== */

/** @brief Sayfaya öğe ekler. */
static void add(item_kind_t kind, item_fn fn, int32_t arg, const char *help, const char *fmt, ...)
    __attribute__((format(printf, 5, 6)));
static void add(item_kind_t kind, item_fn fn, int32_t arg, const char *help, const char *fmt, ...)
{
    item_t *it;
    va_list ap;

    if (s_n >= BODY_ROWS) {
        return;
    }
    it = &s_items[s_n++];
    it->kind = kind;
    it->fn = fn;
    it->arg = arg;
    snprintf(it->help, sizeof it->help, "%s", help != NULL ? help : "");
    va_start(ap, fmt);
    vsnprintf(it->text, sizeof it->text, fmt, ap);
    va_end(ap);
}

/** @brief Durum çubuğu mesajı (sonraki tuşa kadar görünür). */
static void status(bool err, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void status(bool err, const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(s_status, sizeof s_status, fmt, ap);
    va_end(ap);
    s_status_err = err;
}

/** @brief Uygulama sonucunu duruma yazar. */
static void status_err(app_err_t err, const char *ok_msg)
{
    if (app_ok(err)) {
        status(false, "%s", ok_msg);
    } else {
        status(true, "%s", err.msg);
    }
}

/** @brief Oturumun yetkisi var mı (menü öğelerini gizlemek için)? */
static bool has(perm_mask_t perm)
{
    return (console_perms() & perm) == perm;
}

/** @brief Yetki yoksa mesaj kutusu gösterir (gizli öğelere karşı ikinci denetim). */
static bool need(perm_mask_t perm, const char *what)
{
    char msg[96];

    if ((console_perms() & perm) == perm) {
        return true;
    }
    snprintf(msg, sizeof msg, "Bu işlem için '%s' yetkisi gerekiyor.", what);
    ui_msg("Yetki yok", msg);
    return false;
}

/**
 * @brief Bir terminal komutunu düz ekranda çalıştırır, tuş bekler ve menüye döner.
 */
static void run_text(const char *title, const char *cmd)
{
    ui_text_begin(title);
    if (cmd != NULL) {
        console_exec(cmd);
    } else {
        console_app_erase();            /* şifre menüde doğrulandı */
    }
    ui_text_end();
    ui_clear();
}

/** @brief Saati "YYYY-MM-DD HH:MM" olarak yazar ya da "ayarlı değil". */
static void now_str(char *buf, size_t cap)
{
    if (clock_valid()) {
        clock_format(clock_now(), buf, cap);
    } else {
        snprintf(buf, cap, "ayarlı değil");
    }
}

/* ======================================================================== */
/*  Ana sekmesi                                                               */
/* ======================================================================== */

/** @brief Autorun script'inin adını bulur. */
static bool autorun_cb(const script_meta_t *m, void *ctx)
{
    if (m->autorun) {
        snprintf((char *)ctx, SCRIPT_NAME_MAX + 1U, "%s", m->name);
        return false;
    }
    return true;
}

/** @brief "Autorun: ad (etkin / devre dışı: uygulama yüklü)" satırı. */
static void add_autorun_line(void)
{
    char name[SCRIPT_NAME_MAX + 1] = "";

    (void)script_store_foreach(autorun_cb, name);
    if (name[0] == '\0') {
        add(IT_TEXT, NULL, 0, NULL, "  Autorun       " UI_DIM "yok");
    } else if (app_slot_check(NULL) == APP_VALID) {
        add(IT_TEXT, NULL, 0, NULL, "  Autorun       " UI_VALUE "%s" UI_DIM " (devre dışı: uygulama yüklü)", name);
    } else {
        add(IT_TEXT, NULL, 0, NULL, "  Autorun       " UI_VALUE "%s" UI_OK " (açılışta çalışır)", name);
    }
}

/** @brief Script sayısını toplar. */
static bool count_cb(const script_meta_t *m, void *ctx)
{
    (void)m;
    (*(unsigned *)ctx)++;
    return true;
}

/** @brief Ana sayfa: sistem bilgisi (saniyede bir güncellenir). */
static void build_main(void)
{
    monitor_sys_t sys;
    script_status_t st;
    unsigned count = 0;
    app_info_t app;
    char now[24];
    const uint32_t up = xTaskGetTickCount() / configTICK_RATE_HZ;

    monitor_get_sys(&sys);
    script_engine_status(&st);
    (void)script_store_foreach(count_cb, &count);
    (void)app_slot_check(&app);
    now_str(now, sizeof now);

    add(IT_HEAD, NULL, 0, NULL, UI_HEAD "Sistem bilgisi");
    add(IT_TEXT, NULL, 0, NULL, "  Bootloader    " UI_VALUE "%s" UI_BASE " (%s)", FW_VERSION, FW_BUILD_DATE);
    add(IT_TEXT, NULL, 0, NULL, "  İşlemci       " UI_VALUE "%s" UI_BASE " @ " UI_VALUE "%lu MHz", PORT_MCU_NAME,
        (unsigned long)(port_cpu_hz() / 1000000UL));
    add(IT_TEXT, NULL, 0, NULL, "  Uygulama      %s%s" UI_BASE " %s",
        app.state == APP_VALID ? UI_OK : UI_ERR, app.state == APP_VALID ? app.version : app_state_str(app.state),
        app.state == APP_VALID ? "(geçerli)" : "");
    add(IT_TEXT, NULL, 0, NULL, "  CPU yükü      " UI_VALUE "%%%u.%u", sys.cpu_x10 / 10U, sys.cpu_x10 % 10U);
    add(IT_TEXT, NULL, 0, NULL, "  Sıcaklık      " UI_VALUE "%ld.%ld °C" UI_BASE "    VDDA " UI_VALUE "%lu mV",
        (long)(sys.temp_x10 / 10), (long)labs(sys.temp_x10 % 10), (unsigned long)sys.vdda_mv);
    add(IT_TEXT, NULL, 0, NULL, "  Bellek (heap) " UI_VALUE "%u" UI_BASE " / %u bayt boş",
        (unsigned)xPortGetFreeHeapSize(), (unsigned)configTOTAL_HEAP_SIZE);
    add(IT_TEXT, NULL, 0, NULL, "  Çalışma       " UI_VALUE "%lug %02lu:%02lu:%02lu", (unsigned long)(up / 86400U),
        (unsigned long)(up % 86400U / 3600U), (unsigned long)(up % 3600U / 60U), (unsigned long)(up % 60U));
    add(IT_TEXT, NULL, 0, NULL, "  Reset nedeni  " UI_VALUE "%s", monitor_reset_cause());
    add(IT_TEXT, NULL, 0, NULL, "  Tarih / saat  " UI_VALUE "%s", now);
    add(IT_TEXT, NULL, 0, NULL, "%s", "");
    add(IT_HEAD, NULL, 0, NULL, UI_HEAD "Oturum ve script");
    add(IT_TEXT, NULL, 0, NULL, "  Kullanıcı     " UI_VALUE "%s" UI_BASE " (%s)", console_user(), console_role());
    if (st.running) {
        add(IT_TEXT, NULL, 0, NULL, "  Script        " UI_OK "%s çalışıyor" UI_BASE " (%lu sn)", st.name,
            (unsigned long)st.elapsed_s);
    } else {
        add(IT_TEXT, NULL, 0, NULL, "  Script        " UI_VALUE "boşta");
    }
    add(IT_TEXT, NULL, 0, NULL, "  Kayıtlı       " UI_VALUE "%u" UI_BASE " / %u script", count, SCRIPT_MAX_COUNT);
    add_autorun_line();
    add(IT_TEXT, NULL, 0, NULL, "  Heartbeat LED " UI_VALUE "%s", heartbeat_is_enabled() ? "açık" : "kapalı");
}

/* ======================================================================== */
/*  Uygulama sekmesi                                                          */
/* ======================================================================== */

/** @brief Ekranı temizleyip düz terminale geçer (menüden çıkmadan önce). */
static void plain_screen(void)
{
    ui_out(UI_RESET "\x1b[2J\x1b[H");
    ui_cursor(true);
}

/** @brief Uygulamayı başlatır (geçerliyse dönmez). */
static void act_app_start(int32_t arg)
{
    (void)arg;
    if (!need(PERM_FW_START, "fw_start") ||
        !ui_confirm("Uygulamayı başlat", "Çalışan script durdurulup uygulamaya geçilecek. Devam edilsin mi?")) {
        return;
    }
    plain_screen();
    console_exec("app start");
    ui_cursor(false);
    ui_clear();
    status(true, "Uygulama başlatılamadı");
}

/** @brief YMODEM ile uygulama güncellemesi. */
static void act_app_update(int32_t arg)
{
    (void)arg;
    if (!need(PERM_FW_UPDATE, "fw_update") ||
        !ui_confirm("Uygulama güncelle", "Mevcut uygulama silinip YMODEM ile yenisi yüklenecek. Devam edilsin mi?")) {
        return;
    }
    run_text("Uygulama güncelleme (YMODEM)", "app update -y");
}

/**
 * @brief Uygulama alanını siler: fw_erase yetkisi, onay ve şifrenin yeniden
 *        girilmesi gerekir (geri alınamaz).
 */
static void act_app_erase(int32_t arg)
{
    char pass[USER_PASS_MAX + 2] = "";
    user_info_t info;
    bool ok;

    (void)arg;
    if (!need(PERM_FW_ERASE, "fw_erase") ||
        !ui_confirm("Uygulamayı sil", "Uygulama alanı tamamen silinecek. Bu işlem geri alınamaz. Devam edilsin mi?")) {
        return;
    }
    if (!ui_input("Uygulamayı sil", "Onay için şifreniz:", pass, sizeof pass, true)) {
        return;
    }
    ok = userdb_verify(console_user(), pass, &info);
    secure_zero(pass, sizeof pass);
    if (!ok) {
        log_printf("auth: '%s' uygulama silme için şifreyi doğrulayamadı", console_user());
        ui_msg("Uygulamayı sil", "Şifre hatalı; işlem iptal edildi.");
        return;
    }
    run_text("Uygulama siliniyor", NULL);
}

/** @brief Uygulama sayfası. */
static void build_app(void)
{
    app_info_t app;
    const app_state_t st = app_slot_check(&app);
    const bool shown = (st == APP_VALID || st == APP_BAD_CRC);

    add(IT_HEAD, NULL, 0, NULL, UI_HEAD "Uygulama (ana yazılım)");
    add(IT_TEXT, NULL, 0, NULL, "  Durum         %s%s", st == APP_VALID ? UI_OK : UI_ERR, app_state_str(st));
    add(IT_TEXT, NULL, 0, NULL, "  Sürüm         " UI_VALUE "%s", shown ? app.version : "-");
    if (shown) {
        add(IT_TEXT, NULL, 0, NULL, "  Boyut / CRC   " UI_VALUE "%lu" UI_BASE " bayt / " UI_VALUE "%08lX%s",
            (unsigned long)app.size, (unsigned long)app.crc32, app.no_crc ? UI_DIM " (debug)" : "");
    } else {
        add(IT_TEXT, NULL, 0, NULL, "  Boyut / CRC   " UI_VALUE "-");
    }
    add(IT_TEXT, NULL, 0, NULL, "  Flash alanı   " UI_VALUE "0x%08lX" UI_BASE ", %lu KB",
        (unsigned long)PORT_APP_BASE, (unsigned long)(PORT_APP_SIZE / 1024U));
    add(IT_TEXT, NULL, 0, NULL, "%s", "");
    add(IT_HEAD, NULL, 0, NULL, UI_HEAD "İşlemler");
    if (has(PERM_FW_START)) {
        add(IT_ACT, act_app_start, 0, "Bootloader'dan çıkıp uygulamaya geçer. Script durdurulur, pinler serbest kalır.",
            "  Uygulamayı başlat");
    }
    if (has(PERM_FW_UPDATE)) {
        add(IT_ACT, act_app_update, 0, "Önce alan silinir, sonra imzalı .bin YMODEM ile gönderilir "
            "(Tera Term, ExtraPuTTY ya da tools/ymodem_send.py). CRC doğrulanır.",
            "  YMODEM ile güncelle");
    }
    if (has(PERM_FW_ERASE)) {
        add(IT_ACT, act_app_erase, 0, "Uygulama alanını siler (şifreniz yeniden sorulur). Sonraki açılışta "
            "geri sayım olmaz, autorun script'i çalışır.", "  Uygulamayı sil");
    }
    add(IT_TEXT, NULL, 0, NULL, "%s", "");
    add(IT_TEXT, NULL, 0, NULL, UI_DIM "  Açılışta 30 sn tuşa basılmazsa uygulama başlar.");
    add(IT_TEXT, NULL, 0, NULL, UI_DIM "  Uygulama yokken autorun script'i çalışır.");
}

/* ======================================================================== */
/*  Görevler ve günlük sekmeleri (canlı, geniş)                               */
/* ======================================================================== */

/** @brief Yüzdeyi 10 hücrelik çubuk olarak yazar. */
static void bar(char *out, size_t cap, unsigned pct_x10)
{
    const unsigned cells = (pct_x10 + 50U) / 100U;
    size_t o = 0;

    for (unsigned i = 0; i < 10U && o + 4U < cap; i++) {
        o += (size_t)snprintf(out + o, cap - o, "%s", i < cells ? "█" : "░");
    }
}

/** @brief FreeRTOS görevleri: durum, öncelik, boş stack, CPU (saniyede bir). */
static void build_tasks(void)
{
    static monitor_task_t t[MONITOR_MAX_TASKS];
    const size_t n = monitor_get_tasks(t, MONITOR_MAX_TASKS);
    monitor_sys_t sys;
    char b[48];

    monitor_get_sys(&sys);
    bar(b, sizeof b, sys.cpu_x10);
    add(IT_HEAD, NULL, 0, NULL, UI_HEAD "Toplam CPU " UI_VALUE "%3u.%u%%" UI_BASE " %s    " UI_HEAD "Heap boş "
        UI_VALUE "%u" UI_BASE " / %u   " UI_HEAD "Görev " UI_VALUE "%u",
        sys.cpu_x10 / 10U, sys.cpu_x10 % 10U, b, (unsigned)xPortGetFreeHeapSize(),
        (unsigned)configTOTAL_HEAP_SIZE, (unsigned)n);
    add(IT_HEAD, NULL, 0, NULL, UI_HEAD "  Görev            Durum  Önc  Boş stack    CPU%%");   /* UTF-8: elle hizalı */
    for (size_t i = 0; i < n && s_n < BODY_ROWS; i++) {
        bar(b, sizeof b, t[i].cpu_x10);
        add(IT_TEXT, NULL, 0, NULL, "  " UI_VALUE "%-16s" UI_BASE " %-5s %4u %8lu B  %3u.%u  " UI_DIM "%s",
            t[i].name, t[i].state, t[i].prio, (unsigned long)t[i].stack_free,
            t[i].cpu_x10 / 10U, t[i].cpu_x10 % 10U, b);
    }
}

/** @brief Sistem günlüğü: son satırlar, yeni satır gelince anında (canlı). */
static void build_log(void)
{
    static char lines[LIVE_LINES][104];
    char line[104];
    uint32_t since = 0;
    unsigned count = 0, head = 0;

    while (log_history_next(&since, line, sizeof line)) {
        snprintf(lines[head], sizeof lines[head], "%s", line);
        head = (head + 1U) % LIVE_LINES;
        count += (count < LIVE_LINES) ? 1U : 0U;
    }
    add(IT_HEAD, NULL, 0, NULL, UI_HEAD "Sistem günlüğü" UI_BASE "  (son %u satır, canlı)", count);
    for (unsigned i = 0; i < count; i++) {
        const char *l = lines[(head + LIVE_LINES - count + i) % LIVE_LINES];
        add(IT_TEXT, NULL, 0, NULL, "%s%s", strstr(l, "HATA") != NULL ? UI_ERR : UI_BASE, l);
    }
}

/* ======================================================================== */
/*  Script'ler sekmesi                                                        */
/* ======================================================================== */

/** @brief Script öğesi: işlemler menüsünü açar. */
static void act_script(int32_t id);

/** @brief Script listesi öğelerini ekler. */
static bool script_item_cb(const script_meta_t *m, void *ctx)
{
    const script_status_t *st = ctx;
    const bool running = st->running && st->id == m->id;
    char help[ITEM_HELP];

    snprintf(help, sizeof help, "%s%sEnter: düzenle, çalıştır, sil...",
             m->desc[0] != '\0' ? m->desc : "", m->desc[0] != '\0' ? "\n\n" : "");
    add(IT_ACT, act_script, m->id, help, "  %-22s %6lu B  %s%s", m->name, (unsigned long)m->src_size,
        m->autorun ? UI_VALUE "autorun " UI_BASE : "", running ? UI_OK "çalışıyor" UI_BASE : "");
    return true;
}

/** @brief Yeni script: ad sorar ve editörü açar. */
static void act_script_new(int32_t arg)
{
    char name[SCRIPT_NAME_MAX + 2] = "";
    script_meta_t m;
    int32_t id;

    (void)arg;
    if (!need(PERM_SCRIPT_EDIT, "script_edit")) {
        return;
    }
    if (!ui_input("Yeni script", "Script adı (harf, rakam, _ -):", name, sizeof name, false) || name[0] == '\0') {
        return;
    }
    if (!script_name_valid(name)) {
        ui_msg("Hata", "Geçersiz ad: harf, rakam, _ ve - kullanılabilir (en fazla 24).");
        return;
    }
    if (script_store_find_by_name(name, &id)) {
        ui_msg("Hata", "Bu adda bir script zaten var.");
        return;
    }
    memset(&m, 0, sizeof m);
    m.id = -1;
    snprintf(m.name, sizeof m.name, "%.24s", name);
    editor_run(&m, true);
    ui_clear();
}

/** @brief YMODEM ile .lua yükleme. */
static void act_script_upload(int32_t arg)
{
    char name[SCRIPT_NAME_MAX + 2] = "";
    char cmd[48];

    (void)arg;
    if (!need(PERM_SCRIPT_EDIT, "script_edit")) {
        return;
    }
    if (!ui_input("YMODEM ile yükle", "Script adı (boş: dosya adı kullanılır):", name, sizeof name, false)) {
        return;
    }
    if (name[0] != '\0' && !script_name_valid(name)) {
        ui_msg("Hata", "Geçersiz ad: harf, rakam, _ ve - kullanılabilir (en fazla 24).");
        return;
    }
    snprintf(cmd, sizeof cmd, "script upload %s", name);
    run_text("YMODEM ile script yükleme", cmd);
}

static void draw_frame(void);
static void draw_body(void);

/** @brief Log sınıfının menü rengi. */
static const char *live_color(uint8_t cls)
{
    return cls == LOG_ERROR ? UI_ERR : (cls == LOG_SYSTEM ? UI_DIM : UI_BRIGHT);
}

/**
 * @brief Script çıktısını menünün içinde canlı gösterir (geniş gövde).
 *        Ctrl+C / S: durdur, Esc / q: geri dön (script arka planda sürer).
 * @param since Gösterime bu sıra numarasından sonraki satırlarla başlanır
 */
static void live_script(uint32_t since)
{
    static char lines[LIVE_LINES][SCRIPT_LOG_TEXT_MAX + 24];
    unsigned count = 0, head = 0;
    script_log_line_t ln;
    script_status_t st;
    bool stop_sent = false;

    for (;;) {
        script_engine_status(&st);          /* önce durum, sonra satırlar: son satır kaçmaz */
        while (script_log_next(&since, &ln)) {
            snprintf(lines[head], sizeof lines[head], "%s%s", live_color(ln.cls), ln.text);
            head = (head + 1U) % LIVE_LINES;
            count += (count < LIVE_LINES) ? 1U : 0U;
        }
        s_n = 0;
        s_sel = -1;
        if (st.running) {
            add(IT_HEAD, NULL, 0, NULL, UI_HEAD "Script: " UI_VALUE "%s" UI_OK "  ● çalışıyor" UI_BASE "  %lu sn",
                st.name, (unsigned long)st.elapsed_s);
        } else {
            add(IT_HEAD, NULL, 0, NULL, UI_HEAD "Script bitti" UI_BASE "  (çıktı geçmişi: Script'ler > Çıktı geçmişi)");
        }
        for (unsigned i = 0; i < count; i++) {
            add(IT_TEXT, NULL, 0, NULL, "%s", lines[(head + LIVE_LINES - count + i) % LIVE_LINES]);
        }
        if (st.running) {
            status(false, "%s", stop_sent ? "Durdurma isteği gönderildi..." : "Ctrl+C / S: durdur    Esc / Q: geri (arka planda sürer)");
        } else {
            status(false, "Script bitti. Bir tuşa basın.");
        }
        s_wide = true;
        draw_frame();
        draw_body();

        const int k = ui_key(LIVE_MS);
        if (k == KEY_NONE) {
            continue;
        }
        if (!st.running || k == KEY_ESC || k == 'q' || k == 'Q') {
            break;
        }
        if ((k == KEY_CTRL('c') || k == 's' || k == 'S') && need(PERM_SCRIPT_RUN, "script_run")) {
            script_engine_stop();
            stop_sent = true;
        }
        if (k == KEY_CTRL('l')) {
            ui_clear();
        }
    }
    s_status[0] = '\0';
    ui_invalidate();
}

/** @brief Çalışan script'in çıktısını izler (son satırlarla başlar). */
static void act_script_follow(int32_t arg)
{
    const uint32_t seq = script_log_seq();

    (void)arg;
    live_script(seq > LIVE_LINES ? seq - LIVE_LINES : 0U);
}

/** @brief Script'i başlatır ve çıktısını canlı izler. */
static void run_script(int32_t id)
{
    const uint32_t since = script_log_seq();
    const app_err_t err = script_engine_run(id);

    if (!app_ok(err)) {
        status(true, "%s", err.msg);
        return;
    }
    live_script(since);
}

/** @brief Çalışan script'i durdurur. */
static void act_script_stop(int32_t arg)
{
    (void)arg;
    if (need(PERM_SCRIPT_RUN, "script_run")) {
        script_engine_stop();
        status(false, "Durdurma isteği gönderildi");
    }
}

/** @brief Son script çıktıları. */
static void act_script_log(int32_t arg)
{
    (void)arg;
    run_text("Script çıktı geçmişi (son 100 satır)", "script log 100");
}

/** @brief Script işlemleri menüsü. */
static void act_script(int32_t id)
{
    enum { A_RUN, A_EDIT, A_VIEW, A_UPLOAD, A_DESC, A_AUTORUN, A_DEL };
    script_meta_t m;
    script_status_t st;
    char title[48], cmd[48], desc[SCRIPT_DESC_BYTES + 1];
    const char *items[8];
    int acts[8];
    int n = 0, sel;

    if (!script_store_get(id, &m)) {
        status(true, "Script bulunamadı");
        return;
    }
    script_engine_status(&st);
    const bool running = st.running && st.id == id;

    /* Yalnızca yetkisi olan işlemler listelenir. */
    if (has(PERM_SCRIPT_RUN)) {
        items[n] = running ? "Durdur" : "Çalıştır (canlı çıktı)"; acts[n++] = A_RUN;
    }
    items[n] = has(PERM_SCRIPT_EDIT) ? "Düzenle (editör)" : "Editörde aç (salt okunur)"; acts[n++] = A_EDIT;
    items[n] = "Kodu görüntüle"; acts[n++] = A_VIEW;
    if (has(PERM_SCRIPT_EDIT)) {
        items[n] = "YMODEM ile kodu güncelle"; acts[n++] = A_UPLOAD;
        items[n] = "Açıklamayı değiştir";      acts[n++] = A_DESC;
        items[n] = m.autorun ? "Autorun: kapat" : "Autorun: aç (uygulama yokken)"; acts[n++] = A_AUTORUN;
        items[n] = "Sil";                       acts[n++] = A_DEL;
    }
    snprintf(title, sizeof title, "Script: %s", m.name);
    sel = ui_popup(title, items, n, 0);
    ui_invalidate();
    if (sel < 0) {
        return;
    }

    switch (acts[sel]) {
    case A_RUN:
        if (running) {
            act_script_stop(0);
        } else if (need(PERM_SCRIPT_RUN, "script_run")) {
            run_script(id);
        }
        break;
    case A_EDIT:
        editor_run(&m, false);
        ui_clear();
        break;
    case A_VIEW:
        snprintf(cmd, sizeof cmd, "script show %ld", (long)id);
        run_text(m.name, cmd);
        break;
    case A_UPLOAD:
        snprintf(cmd, sizeof cmd, "script upload %s", m.name);
        run_text("YMODEM ile kod güncelleme", cmd);
        break;
    case A_DESC:
        snprintf(desc, sizeof desc, "%s", m.desc);
        if (ui_input("Açıklama", "Açıklama (en fazla 80 karakter):", desc, sizeof desc, false)) {
            status_err(console_script_resave(&m, desc, m.autorun), "Açıklama kaydedildi");
        }
        break;
    case A_AUTORUN:
        status_err(console_script_resave(&m, m.desc, !m.autorun),
                   !m.autorun ? (app_slot_check(NULL) == APP_VALID
                                     ? "Autorun açıldı (uygulama yüklü olduğu için şu an devre dışı)"
                                     : "Autorun açıldı (açılışta bu script çalışır)")
                              : "Autorun kapatıldı");
        break;
    case A_DEL:
        if (running) {
            ui_msg("Sil", "Çalışan script silinemez; önce durdurun.");
        } else {
            snprintf(desc, sizeof desc, "'%s' kalıcı olarak silinsin mi?", m.name);
            if (ui_confirm("Sil", desc)) {
                status_err(script_store_delete(id), "Script silindi");
            }
        }
        break;
    default:
        break;
    }
}

/** @brief Script'ler sayfası. */
static void build_scripts(void)
{
    script_status_t st;
    unsigned count = 0;

    script_engine_status(&st);
    (void)script_store_foreach(count_cb, &count);
    add(IT_HEAD, NULL, 0, NULL, UI_HEAD "Kayıtlı script'ler (%u/%u)", count, SCRIPT_MAX_COUNT);
    if (count == 0U) {
        add(IT_TEXT, NULL, 0, NULL, UI_DIM "  (henüz script yok)");
    }
    (void)script_store_foreach(script_item_cb, &st);
    add_autorun_line();
    add(IT_HEAD, NULL, 0, NULL, UI_HEAD "İşlemler");
    if (has(PERM_SCRIPT_EDIT)) {
        add(IT_ACT, act_script_new, 0, "Yeni bir Lua script'i tam ekran editörde yazın.\n\n"
            "^S kaydet, ^R kaydet ve çalıştır.", "  Yeni script yaz");
        add(IT_ACT, act_script_upload, 0, "Bilgisayardaki .lua dosyasını YMODEM ile gönderin "
            "(Tera Term: Dosya > Aktarım > YMODEM).", "  YMODEM ile .lua yükle");
    }
    if (st.running) {
        add(IT_ACT, act_script_follow, 0, "Çalışan script'in print çıktısını canlı izleyin.",
            "  Çalışan script'i izle (" UI_OK "%s" UI_BASE ", %lu sn)", st.name, (unsigned long)st.elapsed_s);
        if (has(PERM_SCRIPT_RUN)) {
            add(IT_ACT, act_script_stop, 0, "Çalışan script'i durdurur; pinleri serbest bırakılır.",
                "  Çalışan script'i durdur");
        }
    }
    add(IT_ACT, act_script_log, 0, "Son script çıktılarını (print, hatalar) gösterir.", "  Çıktı geçmişi");
}

/* ======================================================================== */
/*  Pinler sekmesi                                                            */
/* ======================================================================== */

/** @brief Pin haritası (saniyede bir güncellenir). */
static void build_pins(void)
{
    char line[ITEM_TEXT];

    add(IT_HEAD, NULL, 0, NULL, UI_HEAD "        0  1  2  3  4  5  6  7  8  9 10 11 12 13 14 15");
    for (uint32_t port = 0; port < PM_PORT_COUNT; port++) {
        size_t o = (size_t)snprintf(line, sizeof line, "   P%c ", (char)('A' + port));
        for (uint32_t pin = 0; pin < PM_PIN_COUNT && o + 24U < sizeof line; pin++) {
            const char *sym;
            if (!pm_is_allowed(port, pin)) {
                sym = UI_ERR "K";
            } else {
                switch (pm_owner(port, pin)) {
                case OWNER_SCRIPT: sym = UI_VALUE "S"; break;
                case OWNER_SYSTEM: sym = UI_OK "Y"; break;
                default:           sym = UI_DIM "."; break;
                }
            }
            o += (size_t)snprintf(line + o, sizeof line - o, "  %s" UI_BASE, sym);
        }
        add(IT_TEXT, NULL, 0, NULL, "%s", line);
    }
    add(IT_TEXT, NULL, 0, NULL, "%s", "");
    add(IT_TEXT, NULL, 0, NULL, "   " UI_DIM "." UI_BASE " serbest      " UI_VALUE "S" UI_BASE " script kullanıyor");
    add(IT_TEXT, NULL, 0, NULL, "   " UI_OK "Y" UI_BASE " sistem       " UI_ERR "K" UI_BASE " kilitli");
}

/* ======================================================================== */
/*  Kullanıcılar sekmesi                                                      */
/* ======================================================================== */

static const char *const k_role_items[ROLE_COUNT] = { "admin", "operator", "viewer" };

/** @brief Şifreyi iki kez sorar. */
static bool ask_pass(char *p1, char *p2, size_t cap)
{
    char prompt[48];

    p1[0] = p2[0] = '\0';
    snprintf(prompt, sizeof prompt, "Yeni şifre (en az %u karakter):", USER_PASS_MIN);
    if (!ui_input("Şifre", prompt, p1, cap, true) || !ui_input("Şifre", "Yeni şifre (tekrar):", p2, cap, true)) {
        return false;
    }
    if (strcmp(p1, p2) != 0) {
        ui_msg("Hata", "Şifreler eşleşmiyor.");
        return false;
    }
    return true;
}

/** @brief Kullanıcı işlemleri. */
static void act_user(int32_t idx)
{
    char name[USER_NAME_MAX + 1], title[48], msg[96];
    char p1[USER_PASS_MAX + 2], p2[USER_PASS_MAX + 2];
    static const char *const items[] = { "Rolü değiştir", "Şifresini değiştir", "Sil" };
    int sel, role;

    if (idx < 0 || (size_t)idx >= s_user_count) {
        return;
    }
    snprintf(name, sizeof name, "%s", s_users[idx].name);
    snprintf(title, sizeof title, "Kullanıcı: %s", name);
    sel = ui_popup(title, items, 3, 0);
    ui_invalidate();
    if (sel == 0) {
        for (role = 0; role < (int)ROLE_COUNT && strcmp(k_role_items[role], s_users[idx].role) != 0; role++) { }
        role = ui_popup("Rol", k_role_items, (int)ROLE_COUNT, role);
        if (role >= 0) {
            status_err(userdb_set_role(name, k_role_items[role]), "Rol değiştirildi");
        }
    } else if (sel == 1) {
        if (ask_pass(p1, p2, sizeof p1)) {
            status_err(userdb_set_pass(name, p1), "Şifre değiştirildi");
        }
    } else if (sel == 2) {
        snprintf(msg, sizeof msg, "'%s' kullanıcısı silinsin mi?", name);
        if (ui_confirm("Sil", msg)) {
            status_err(userdb_delete(name, console_user()), "Kullanıcı silindi");
        }
    }
    secure_zero(p1, sizeof p1);
    secure_zero(p2, sizeof p2);
}

/** @brief Yeni kullanıcı ekler. */
static void act_user_add(int32_t arg)
{
    char name[USER_NAME_MAX + 2] = "";
    char p1[USER_PASS_MAX + 2], p2[USER_PASS_MAX + 2];
    int role;

    (void)arg;
    p1[0] = p2[0] = '\0';
    if (!ui_input("Yeni kullanıcı", "Kullanıcı adı (3-16; harf, rakam, _ . -):", name, sizeof name, false) ||
        name[0] == '\0') {
        return;
    }
    role = ui_popup("Rol", k_role_items, (int)ROLE_COUNT, 2);
    if (role < 0) {
        return;
    }
    if (ask_pass(p1, p2, sizeof p1)) {
        status_err(userdb_add(name, p1, k_role_items[role]), "Kullanıcı eklendi");
    }
    secure_zero(p1, sizeof p1);
    secure_zero(p2, sizeof p2);
}

/** @brief Rol yetkilerini işaretli listeyle düzenler (arg: rol indeksi). */
static void act_role_perms(int32_t r)
{
    static char text[PERM_COUNT][64];
    static const char *labels[PERM_COUNT];
    perm_mask_t perms[ROLE_COUNT];
    uint32_t mask;
    char title[40];

    for (unsigned i = 0; i < PERM_COUNT; i++) {
        snprintf(text[i], sizeof text[i], "%-12s %s", perm_name(i), perm_desc(i));
        labels[i] = text[i];
    }
    for (unsigned i = 0; i < ROLE_COUNT; i++) {
        perms[i] = userdb_role_perms(userdb_role_name(i));
    }
    mask = perms[r];
    snprintf(title, sizeof title, "Rol yetkileri: %s", userdb_role_name((unsigned)r));
    if (ui_checklist(title, labels, (int)PERM_COUNT, &mask)) {
        perms[r] = (perm_mask_t)mask;
        status_err(userdb_set_role_perms(perms), "Rol yetkileri kaydedildi");
    }
}

/** @brief Kendi şifresini değiştirir. */
static void act_own_pass(int32_t arg)
{
    char old_pass[USER_PASS_MAX + 2] = "";
    char p1[USER_PASS_MAX + 2], p2[USER_PASS_MAX + 2];
    user_info_t info;

    (void)arg;
    p1[0] = p2[0] = '\0';
    if (!ui_input("Şifre değiştir", "Mevcut şifre:", old_pass, sizeof old_pass, true)) {
        return;
    }
    if (!userdb_verify(console_user(), old_pass, &info)) {
        ui_msg("Hata", "Mevcut şifre hatalı.");
    } else if (ask_pass(p1, p2, sizeof p1)) {
        status_err(userdb_set_pass(console_user(), p1), "Şifreniz değiştirildi");
    }
    secure_zero(old_pass, sizeof old_pass);
    secure_zero(p1, sizeof p1);
    secure_zero(p2, sizeof p2);
}

/** @brief Kullanıcılar sayfası. */
static void build_users(void)
{
    char last[20];

    s_user_count = userdb_list(s_users, USER_MAX_COUNT);
    add(IT_HEAD, NULL, 0, NULL, UI_HEAD "  Kullanıcı        Rol       Son giriş");   /* UTF-8: elle hizalı */
    for (size_t i = 0; i < s_user_count; i++) {
        clock_format(s_users[i].last_login, last, sizeof last);
        add(IT_ACT, act_user, (int32_t)i, "Enter: rol, şifre, sil.", "  %-16s %-9s %s", s_users[i].name,
            s_users[i].role, last);
    }
    add(IT_TEXT, NULL, 0, NULL, "%s", "");
    add(IT_ACT, act_user_add, 0, "Yeni kullanıcı ekleyin ve rolünü seçin.", "  Yeni kullanıcı ekle");
    add(IT_ACT, act_role_perms, 1, "operator rolünün yetkilerini işaretleyin. admin her zaman tüm yetkilere sahiptir.",
        "  Rol yetkileri: operator");
    add(IT_ACT, act_role_perms, 2, "viewer rolünün yetkilerini işaretleyin.", "  Rol yetkileri: viewer");
}

/* ======================================================================== */
/*  Oturum                                                                    */
/* ======================================================================== */

/** @brief Oturumu kapatır. */
static void act_logout(int32_t arg)
{
    (void)arg;
    s_exit = true;
    s_exit_code = MENU_EXIT_LOGOUT;
}

/** @brief Komut satırına geçer. */
static void act_cli(int32_t arg)
{
    (void)arg;
    s_exit = true;
    s_exit_code = MENU_EXIT_CLI;
}

/* ======================================================================== */
/*  Sistem sekmesi                                                            */
/* ======================================================================== */

/** @brief Tarih/saat ayarı. */
static void act_date(int32_t arg)
{
    char buf[24];
    char cmd[40];

    (void)arg;
    if (!need(PERM_SETTINGS, "settings")) {
        return;
    }
    if (clock_valid()) {
        clock_format(clock_now(), buf, sizeof buf);
    } else {
        snprintf(buf, sizeof buf, "2026-01-01 00:00");
    }
    if (!ui_input("Tarih / saat", "Yerel saat (YYYY-AA-GG SS:DD):", buf, sizeof buf, false)) {
        return;
    }
    snprintf(cmd, sizeof cmd, "date %s", buf);
    ui_out(UI_RESET "\x1b[2J\x1b[H");               /* komutun çıktısı tek satır: durum çubuğuna yansıt */
    console_exec(cmd);
    ui_clear();
    status(!clock_valid(), clock_valid() ? "Saat ayarlandı" : "Biçim hatalı (ör. 2026-12-02 14:30)");
}

/** @brief Heartbeat LED aç/kapat. */
static void act_heartbeat(int32_t arg)
{
    const bool on = !heartbeat_is_enabled();

    (void)arg;
    if (!need(PERM_SETTINGS, "settings")) {
        return;
    }
    if (heartbeat_set_enabled(on)) {
        status(false, "Heartbeat %s", on ? "açıldı" : "kapatıldı (LED pini script'lere açık)");
    } else {
        status(true, "Heartbeat LED'i şu an bir script tarafından kullanılıyor");
    }
}


/** @brief Yeniden başlatma. */
static void act_reboot(int32_t arg)
{
    (void)arg;
    if (need(PERM_REBOOT, "reboot") && ui_confirm("Yeniden başlat", "Kart yeniden başlatılsın mı?")) {
        ui_out(UI_RESET "\x1b[2J\x1b[H");
        ui_cursor(true);
        console_exec("reboot");
    }
}

/** @brief Fabrika ayarları. */
static void act_factory(int32_t arg)
{
    (void)arg;
    if (need(PERM_FACTORY, "factory") &&
        ui_confirm("Fabrika ayarları", "Kullanıcılar ve rol yetkileri sıfırlanacak (admin/admin123). "
                                       "Script'ler korunur. Devam edilsin mi?")) {
        ui_out(UI_RESET "\x1b[2J\x1b[H");
        ui_cursor(true);
        factory_reset_apply();
        console_exec("reboot");
    }
}

/** @brief Sistem sayfası: yalnızca yetkisi olan bölümler gösterilir. */
static void build_system(void)
{
    char now[24];

    if (has(PERM_SETTINGS)) {
        now_str(now, sizeof now);
        add(IT_HEAD, NULL, 0, NULL, UI_HEAD "Ayarlar");
        add(IT_ACT, act_date, 0, "Ağ olmadığı için saat buradan ayarlanır. RTC sayesinde reset'te korunur.",
            "  Tarih / saat                 " UI_VALUE "[%s]", now);
        add(IT_ACT, act_heartbeat, 0, "Kart LED'i 1 Hz yanıp söner. Kapatınca pin script'lere açılır.",
            "  Heartbeat LED                " UI_VALUE "[%s]", heartbeat_is_enabled() ? "Açık" : "Kapalı");
        add(IT_TEXT, NULL, 0, NULL, "%s", "");
    }
    if (has(PERM_REBOOT) || has(PERM_FACTORY)) {
        add(IT_HEAD, NULL, 0, NULL, UI_HEAD "Bakım");
        if (has(PERM_REBOOT)) {
            add(IT_ACT, act_reboot, 0, "Kartı yeniden başlatır (geri sayımdan sonra uygulama açılır).",
                "  Yeniden başlat");
        }
        if (has(PERM_FACTORY)) {
            add(IT_ACT, act_factory, 0, "Kullanıcıları ve rol yetkilerini sıfırlar; script'ler ve uygulama kalır.",
                "  Fabrika ayarları");
        }
        add(IT_TEXT, NULL, 0, NULL, "%s", "");
    }
    add(IT_HEAD, NULL, 0, NULL, UI_HEAD "Oturum");
    add(IT_ACT, act_own_pass, 0, "Kendi şifrenizi değiştirin.", "  Şifremi değiştir");
    if (has(PERM_CLI)) {
        add(IT_ACT, act_cli, 0, "Klasik komut satırına geçer. Menüye dönmek için 'menu' yazın.",
            "  Komut satırına geç (CLI)");
    }
    add(IT_ACT, act_logout, 0, "Oturumu kapatır. Kimse giriş yapmazsa 60 sn sonra uygulama başlar.",
        "  Oturumu kapat");
}

/* ======================================================================== */
/*  Çizim ve döngü                                                            */
/* ======================================================================== */

static const tab_t k_tabs[] = {
    { "Ana",       build_main,    "Sistem bilgisi canlı güncellenir.\n\n←→ ile sekmeler arasında gezinin.", 1000U, false, PERM_DASH },
    { "Uygulama",  build_app,     "Ana yazılımın durumu, başlatma ve YMODEM ile güncelleme.", 1000U, false, PERM_FW_ANY },
    { "Script",    build_scripts, "Script'i seçip Enter'a basın.", 1000U, false, PERM_SCRIPT_VIEW },
    { "Görevler",  build_tasks,   "", 1000U, true, PERM_MONITOR },
    { "Günlük",    build_log,     "", 250U, true, PERM_MONITOR },
    { "Pinler",    build_pins,    "Pinlerin anlık durumu.\n\nKilitli pinler port/<seri>/script_pins.h dosyasında.", 500U, false, PERM_MONITOR },
    { "Kullanıcı", build_users,   "Kullanıcı ve rol yönetimi.", 1000U, false, PERM_USERS },
    { "Sistem",    build_system,  "Ayarlar, bakım ve oturum.", 1000U, false, 0 },
};
#define TAB_COUNT (sizeof k_tabs / sizeof k_tabs[0])

/** @brief Sekme bu oturumda görünür mü (yetkilerinden biri var mı)? */
static bool tab_visible(unsigned i)
{
    return k_tabs[i].perm == 0U || (console_perms() & k_tabs[i].perm) != 0U;
}

/** @brief Görünür bir sonraki/önceki sekmeye geçer (Sistem her zaman görünür). */
static void step_tab(int dir)
{
    do {
        s_tab = (unsigned)((int)s_tab + dir + (int)TAB_COUNT) % TAB_COUNT;
    } while (!tab_visible(s_tab));
    s_sel = -1;
}

/** @brief Başlık, sekme ve sabit satırları çizer. */
static void draw_frame(void)
{
    char row[640], fit[640], title[128];
    size_t o = 0;

    const char *who = console_user();
    const size_t left = 2U + ui_cols(PORT_BOARD_NAME) + 22U;           /* "  <kart>  ·  Bootloader Menüsü" */
    const size_t right = strlen(who) + strlen(console_role()) + 5U;    /* ad/rol ASCII */
    const int pad = (left + right < UI_W) ? (int)(UI_W - left - right) : 1;

    snprintf(title, sizeof title, "  %s  ·  Bootloader Menüsü%*s%s (%s)  ", PORT_BOARD_NAME, pad, "",
             who, console_role());
    snprintf(row, sizeof row, UI_TITLE "%s", ui_fit(fit, sizeof fit, title, UI_W));
    ui_row(1, row);

    o = (size_t)snprintf(row, sizeof row, UI_BASE " ");
    for (unsigned i = 0; i < TAB_COUNT; i++) {
        if (tab_visible(i)) {
            o += (size_t)snprintf(row + o, sizeof row - o, "%s %s " UI_BASE " ", i == s_tab ? UI_SEL : UI_BRIGHT,
                                  k_tabs[i].name);
        }
    }
    ui_row(2, ui_fit(fit, sizeof fit, row, UI_W));

    o = (size_t)snprintf(row, sizeof row, UI_BASE);
    for (unsigned i = 0; i < UI_W; i++) {
        o += (size_t)snprintf(row + o, sizeof row - o, (!s_wide && i == LEFT_W + 2U) ? "┬" : "─");
    }
    ui_row(3, row);
    o = (size_t)snprintf(row, sizeof row, UI_BASE);
    for (unsigned i = 0; i < UI_W; i++) {
        o += (size_t)snprintf(row + o, sizeof row - o, (!s_wide && i == LEFT_W + 2U) ? "┴" : "─");
    }
    ui_row(BODY_TOP + BODY_ROWS, row);

    snprintf(row, sizeof row, UI_TITLE "%s",
             ui_fit(fit, sizeof fit, "  ←→ Sekme   ↑↓ Seç   Enter Aç   Esc Çıkış   ^L Ekranı yenile", UI_W));
    ui_row(UI_ROWS, row);
}

/** @brief Yardım metnini HELP_W sütunluk satırlara böler. */
static unsigned help_lines(const char *text, char lines[][96], unsigned max)
{
    unsigned n = 0;

    while (*text != '\0' && n < max) {
        size_t o = 0, cols = 0, sp = 0;
        const char *p = text, *cut = NULL;

        while (*p != '\0' && *p != '\n') {
            const bool lead = ((unsigned char)*p & 0xC0U) != 0x80U;
            if (lead && cols == HELP_W) {
                break;
            }
            if (*p == ' ') {
                sp = o;
                cut = p;
            }
            lines[n][o++] = *p++;
            cols += lead ? 1U : 0U;
        }
        if (*p != '\0' && *p != '\n' && cut != NULL) {
            o = sp;
            p = cut + 1;
        } else if (*p == '\n') {
            p++;
        }
        lines[n][o] = '\0';
        n++;
        text = p;
    }
    return n;
}

/** @brief Gövde (öğeler + yardım) ve durum satırını çizer. */
static void draw_body(void)
{
    static char help[BODY_ROWS][96];
    char row[700], left[600], right[160];
    const char *help_src = (s_sel >= 0 && s_items[s_sel].help[0] != '\0') ? s_items[s_sel].help
                                                                          : k_tabs[s_tab].help;
    const unsigned hn = help_lines(help_src, help, BODY_ROWS);

    for (unsigned r = 0; r < BODY_ROWS; r++) {
        const bool sel = (int)r == s_sel;
        char text[ITEM_TEXT + 16];

        if (s_wide) {                       /* geniş sayfa: yardım sütunu yok */
            snprintf(text, sizeof text, UI_BASE " %s", r < s_n ? s_items[r].text : "");
            ui_row(BODY_TOP + r, ui_fit(left, sizeof left, text, UI_W));
            continue;
        }

        if (r < s_n) {
            snprintf(text, sizeof text, "%s%s", sel ? UI_SEL : UI_BASE, s_items[r].text);
            if (sel) {                      /* seçili satırda iç renkleri seçim rengine çevir */
                char plain[ITEM_TEXT];
                size_t o = 0;
                for (const char *p = s_items[r].text; *p != '\0' && o + 1U < sizeof plain;) {
                    if (p[0] == '\x1b' && p[1] == '[') {
                        while (*p != '\0' && *p != 'm') {
                            p++;
                        }
                        p += (*p == 'm') ? 1 : 0;
                        continue;
                    }
                    plain[o++] = *p++;
                }
                plain[o] = '\0';
                snprintf(text, sizeof text, UI_SEL "%s", plain);
            }
        } else {
            snprintf(text, sizeof text, UI_BASE);
        }
        ui_fit(left, sizeof left, text, LEFT_W);
        snprintf(right, sizeof right, " %.95s", r < hn ? help[r] : "");
        char rfit[200];
        snprintf(row, sizeof row, UI_BASE " %s%s" UI_BASE "│" UI_DIM "%s", left, sel ? UI_BASE " " : " ",
                 ui_fit(rfit, sizeof rfit, right, HELP_W + 1U));
        ui_row(BODY_TOP + r, row);
    }

    snprintf(right, sizeof right, " %s", s_status);
    snprintf(row, sizeof row, "%s%s", s_status_err ? UI_ERR : UI_OK, ui_fit(left, sizeof left, right, UI_W));
    ui_row(BODY_TOP + BODY_ROWS + 1U, row);
}

/** @brief Seçimi bir sonraki seçilebilir öğeye taşır (dir: +1/-1). */
static void move_sel(int dir)
{
    if (s_n == 0U) {
        s_sel = -1;
        return;
    }
    for (size_t i = 0; i < s_n; i++) {
        s_sel += dir;
        if (s_sel < 0) {
            s_sel = (int)s_n - 1;
        } else if (s_sel >= (int)s_n) {
            s_sel = 0;
        }
        if (s_items[s_sel].kind == IT_ACT) {
            return;
        }
    }
    s_sel = -1;                             /* sayfada seçilebilir öğe yok */
}

/** @brief Sayfayı yeniden oluşturur; seçim geçersizse ilk seçilebilir öğeye gider. */
static void rebuild(void)
{
    s_n = 0;
    k_tabs[s_tab].build();
    if (s_sel >= (int)s_n || (s_sel >= 0 && s_items[s_sel].kind != IT_ACT) || s_sel < 0) {
        s_sel = -1;
        move_sel(1);
    }
}

/** @brief Menü döngüsü. */
menu_exit_t console_menu_run(void)
{
    const bool was_quiet = log_is_quiet();
    TickType_t last_key = xTaskGetTickCount();
    TickType_t last_build = 0;

    log_set_quiet(true);                    /* log satırları ekranı bozmasın; geçmişte tutulur */
    s_exit = false;
    s_tab = TAB_COUNT - 1U;                 /* Sistem; ilk görünür sekmeye ilerle */
    step_tab(1);
    s_sel = -1;
    s_status[0] = '\0';
    ui_cursor(false);
    ui_clear();

    while (!s_exit) {
        const uint32_t period = k_tabs[s_tab].refresh_ms;
        TickType_t now = xTaskGetTickCount();
        int k;

        /* Sayfa kendi aralığında yeniden oluşturulur; tuşa basılınca hemen. */
        if (last_build == 0U || now - last_build >= pdMS_TO_TICKS(period)) {
            rebuild();
            last_build = now;
        }
        s_wide = k_tabs[s_tab].wide;
        draw_frame();
        draw_body();
        now = xTaskGetTickCount();
        const uint32_t elapsed = (uint32_t)(now - last_build) * portTICK_PERIOD_MS;
        k = ui_key(elapsed < period ? period - elapsed : 1U);
        if (k == KEY_NONE) {
            if (xTaskGetTickCount() - last_key >= pdMS_TO_TICKS(IDLE_MS)) {
                s_exit_code = MENU_EXIT_LOGOUT;
                break;
            }
            continue;
        }
        last_key = xTaskGetTickCount();
        last_build = 0;                     /* tuştan sonra sayfayı hemen yenile */
        s_status[0] = '\0';
        switch (k) {
        case KEY_LEFT:
            step_tab(-1);
            break;
        case KEY_RIGHT: case KEY_TAB:
            step_tab(1);
            break;
        case KEY_UP:   move_sel(-1); break;
        case KEY_DOWN: move_sel(1); break;
        case KEY_ENTER:
            if (s_sel >= 0 && s_items[s_sel].fn != NULL) {
                s_items[s_sel].fn(s_items[s_sel].arg);
                ui_invalidate();
            }
            break;
        case KEY_ESC:
            if (ui_confirm("Çıkış", "Oturum kapatılsın mı?")) {
                act_logout(0);
            }
            break;
        case KEY_CTRL('l'):
            ui_clear();
            break;
        default:
            break;
        }
    }

    ui_out(UI_RESET "\x1b[2J\x1b[H");
    ui_cursor(true);
    ui_invalidate();
    log_set_quiet(was_quiet);
    return s_exit_code;
}
