/**
 * @file    console.c
 * @brief   Bootloader terminali: açılış geri sayımı, giriş, yetki denetimli
 *          komutlar ve uygulamanın başlatılması/güncellenmesi.
 *
 * Açılışta geçerli bir uygulama varsa BOOT_WAIT_S saniye geri sayılır; bu sürede
 * bir tuşa basılmazsa uygulama başlatılır. Tuşa basılırsa giriş istenir.
 * Girişte LOGIN_IDLE_MS boyunca hiçbir şey yazılmazsa geri sayım yeniden başlar.
 */
#include "console/console.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "port.h"
#include "auth/ratelimit.h"
#include "auth/user_db.h"
#include "boot/app_slot.h"
#include "script/script_host.h"
#include "sys/clock.h"
#include "console/console_cmds.h"
#include "console/console_menu.h"
#include "sys/factory_reset.h"
#include "sys/heartbeat.h"
#include "sys/log.h"
#include "sys/monitor.h"
#include "util/fmt.h"
#include "util/sha256.h"
#include "util/timeconv.h"

#define CONSOLE_LINE_MAX     160
#define CONSOLE_ARGV_MAX     16
#define CONSOLE_IDLE_MS      (30U * 60U * 1000U)
#define CONSOLE_RL_KEY       0xFFFFFFFFUL      /* rate-limit anahtarı */
/* Menü çizimi ve editörün Lua sözdizimi kontrolü (ayrıştırıcı özyinelemeli) için geniş stack */
#define CONSOLE_TASK_STACK   4096U
#define BOOT_WAIT_S          30U               /* giriş yapılmazsa uygulamaya geçiş */
#define LOGIN_IDLE_MS        60000U            /* giriş ekranında sessizlik -> geri sayım */
#define APP_YMODEM_START_S   60U

/** @brief Terminal oturumu. */
typedef struct {
    char        user[USER_NAME_MAX + 1];
    char        role[ROLE_NAME_MAX + 1];
    perm_mask_t perms;
    bool        logged_in;
} console_session_t;

/** @brief Giriş denemesinin sonucu. */
typedef enum {
    LOGIN_OK = 0,
    LOGIN_FAIL,
    LOGIN_IDLE                          /* hiçbir şey yazılmadı */
} login_result_t;

static console_session_t s_sess;
static bool              s_want_menu;      /* CLI'dan 'menu' komutu */
static bool              s_stay;           /* geri sayım yok: bootloader'da kal (uygulama
                                               istedi ya da geçerli uygulama yok) */

/* ======================================================================== */
/*  Çıktı                                                                     */
/* ======================================================================== */

/** @brief Biçimli çıktı; '\n' karakterlerini CRLF'e çevirir. */
void console_printf(const char *fmt, ...)
{
    char buf[256];
    char out[300];
    size_t o = 0;
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n <= 0) {
        return;
    }
    for (int i = 0; i < n && i < (int)sizeof buf - 1 && o < sizeof out - 2U; i++) {
        if (buf[i] == '\n') {
            out[o++] = '\r';
        }
        out[o++] = buf[i];
    }
    log_write_raw(out, (unsigned)o);
}

/** @brief Oturum açmış kullanıcının adı. */
const char *console_user(void)
{
    return s_sess.logged_in ? s_sess.user : "";
}

/** @brief Oturum açmış kullanıcının rolü. */
const char *console_role(void)
{
    return s_sess.logged_in ? s_sess.role : "";
}

/** @brief Oturumun yetki maskesi. */
perm_mask_t console_perms(void)
{
    return s_sess.logged_in ? s_sess.perms : 0U;
}

/** @brief Oturumu kapatır. */
void console_logout(void)
{
    memset(&s_sess, 0, sizeof s_sess);
}

/**
 * @brief Oturumun yetkisini denetler; yoksa "Yetki yok" yazar.
 * @return Yetki varsa true
 */
bool console_require(perm_mask_t perm)
{
    if ((s_sess.perms & perm) == perm) {
        return true;
    }
    console_printf("Yetki yok\n");
    return false;
}

/* ======================================================================== */
/*  Satır okuma                                                               */
/* ======================================================================== */

/**
 * @brief Bir satır okur (yankı, backspace). hidden ise '*' basılır.
 * @return Satır uzunluğu; zaman aşımında -1
 */
int console_read_line(char *buf, size_t cap, bool hidden, uint32_t timeout_ms)
{
    size_t n = 0;

    for (;;) {
        int c = log_getc(timeout_ms);

        if (c < 0) {
            return -1;
        }
        if (c == '\r' || c == '\n') {
            if (c == '\n' && n == 0U) {
                continue;               /* CRLF'in LF'i */
            }
            console_printf("\n");
            buf[n] = '\0';
            return (int)n;
        }
        if ((c == 0x08 || c == 0x7F) && n > 0U) {
            n--;
            console_printf("\b \b");
            continue;
        }
        if (c == 0x03) {                /* Ctrl+C */
            console_printf("^C\n");
            buf[0] = '\0';
            return 0;
        }
        if (c >= 0x20 && c < 0x7F && n + 1U < cap) {
            const char echo = hidden ? '*' : (char)c;
            buf[n++] = (char)c;
            log_write_raw(&echo, 1);
        }
    }
}

/** @brief Satırı boşluklardan argümanlara böler. */
static int split_args(char *line, char **argv, int max)
{
    int argc = 0;
    char *save = NULL;

    for (char *t = strtok_r(line, " \t", &save); t != NULL && argc < max;
         t = strtok_r(NULL, " \t", &save)) {
        argv[argc++] = t;
    }
    return argc;
}

/* ======================================================================== */
/*  Giriş                                                                     */
/* ======================================================================== */

/**
 * @brief Uygulamayı başlatır: çalışan script durdurulur (pinler serbest kalır),
 *        sonra reset sonrası uygulamaya atlanır. Uygulama geçersizse döner.
 */
static void start_app(void)
{
    app_info_t info;

    if (app_slot_check(&info) != APP_VALID) {
        console_printf("Uygulama başlatılamaz: %s\n", app_state_str(info.state));
        return;
    }
    script_engine_stop();
    console_printf("Uygulama %s başlatılıyor...\n", info.version);
    log_printf("boot: uygulamaya geçiliyor (%s)", info.version);
    vTaskDelay(pdMS_TO_TICKS(300));     /* script dursun, çıktı UART'tan çıksın */
    app_slot_start();
}

/**
 * @brief Açılış geri sayımı: tuşa basılırsa döner; süre dolarsa uygulamayı
 *        başlatır. Geçerli uygulama yoksa ya da "kal" isteği varsa hemen döner.
 */
static void boot_countdown(void)
{
    app_info_t info;
    const bool was_quiet = log_is_quiet();

    if (s_stay) {
        return;
    }
    if (app_slot_check(&info) != APP_VALID) {
        console_printf("\nUygulama: %s. Bootloader'da kalınıyor.\n", app_state_str(info.state));
        s_stay = true;
        return;
    }
    log_rx_flush();
    log_set_quiet(true);                /* geri sayım satırı bozulmasın */
    console_printf("\nUygulama: %s (%lu bayt)\n", info.version, (unsigned long)info.size);
    for (uint32_t left = BOOT_WAIT_S; left > 0U; left--) {
        console_printf("\rBootloader menüsü için bir tuşa basın... %2lu sn ", (unsigned long)left);
        if (log_getc(1000U) >= 0) {
            vTaskDelay(pdMS_TO_TICKS(50));
            log_rx_flush();             /* ok tuşu gibi çok baytlı dizileri at */
            log_set_quiet(was_quiet);
            console_printf("\n");
            return;
        }
    }
    console_printf("\n");
    log_set_quiet(was_quiet);
    start_app();
    s_stay = true;                      /* başlatılamadıysa bootloader'da kal */
}

/**
 * @brief Kullanıcı adı/şifre sorar ve doğrular.
 */
static login_result_t login_prompt(void)
{
    char user[USER_NAME_MAX + 2];
    char pass[USER_PASS_MAX + 2];
    user_info_t info;
    uint32_t wait;
    int n;

    console_printf("\n%s bootloader - giriş: ", PORT_BOARD_NAME);
    n = console_read_line(user, sizeof user, false, s_stay ? portMAX_DELAY : LOGIN_IDLE_MS);
    if (n < 0) {
        console_printf("\n");
        return LOGIN_IDLE;
    }
    if (n == 0) {
        return LOGIN_FAIL;
    }
    console_printf("Şifre: ");
    if (console_read_line(pass, sizeof pass, true, LOGIN_IDLE_MS) < 0) {
        console_printf("\n");
        return LOGIN_IDLE;
    }

    wait = ratelimit_check(CONSOLE_RL_KEY);
    if (wait > 0U) {
        console_printf("Çok fazla hatalı deneme, %lu sn bekleyin\n", (unsigned long)wait);
        secure_zero(pass, sizeof pass);
        return LOGIN_FAIL;
    }
    const bool ok = userdb_verify(user, pass, &info);
    secure_zero(pass, sizeof pass);
    if (!ok) {
        ratelimit_fail(CONSOLE_RL_KEY);
        log_printf("auth: hatalı konsol girişi '%s'", user);
        console_printf("Kullanıcı adı veya şifre hatalı\n");
        return LOGIN_FAIL;
    }
    ratelimit_success(CONSOLE_RL_KEY);
    userdb_touch_login(info.name);
    strcpy(s_sess.user, info.name);
    strcpy(s_sess.role, info.role);
    s_sess.perms = userdb_role_perms(info.role);
    s_sess.logged_in = true;
    console_printf("Hoş geldin %s (%s).\n", s_sess.user, s_sess.role);
    return LOGIN_OK;
}

/* ======================================================================== */
/*  Komutlar                                                                  */
/* ======================================================================== */

/** @brief whoami: oturum bilgisini yazar. */
static void cmd_whoami(int argc, char **argv)
{
    (void)argc; (void)argv;
    console_printf("%s (%s)\n", s_sess.user, s_sess.role);
}

/** @brief logout: oturumu kapatır. */
static void cmd_logout(int argc, char **argv)
{
    (void)argc; (void)argv;
    memset(&s_sess, 0, sizeof s_sess);
    console_printf("Çıkış yapıldı\n");
}

/** @brief sysinfo: sistem özeti. */
static void cmd_sysinfo(int argc, char **argv)
{
    monitor_sys_t sys;
    char now[20];
    const uint32_t up = xTaskGetTickCount() / configTICK_RATE_HZ;

    (void)argc; (void)argv;
    monitor_get_sys(&sys);
    clock_format(clock_now(), now, sizeof now);
    console_printf("Bootloader: %s (%s), %s\n", FW_VERSION, FW_BUILD_DATE, PORT_MCU_NAME);
    console_printf("CPU      : %lu MHz, yük %%%u.%u\n",
                   (unsigned long)(port_cpu_hz() / 1000000UL), sys.cpu_x10 / 10U, sys.cpu_x10 % 10U);
    console_printf("Sıcaklık : %ld.%ld C, VDDA %lu mV\n", (long)(sys.temp_x10 / 10),
                   (long)labs(sys.temp_x10 % 10), (unsigned long)sys.vdda_mv);
    console_printf("Heap     : %u / %u bayt boş (en düşük %u)\n", (unsigned)xPortGetFreeHeapSize(),
                   (unsigned)configTOTAL_HEAP_SIZE, (unsigned)xPortGetMinimumEverFreeHeapSize());
    console_printf("Çalışma  : %lug %02lu:%02lu:%02lu, reset: %s\n", (unsigned long)(up / 86400U),
                   (unsigned long)(up % 86400U / 3600U), (unsigned long)(up % 3600U / 60U),
                   (unsigned long)(up % 60U), monitor_reset_cause());
    console_printf("Saat     : %s\n", now);
}

/** @brief tasks: FreeRTOS task tablosu. */
static void cmd_tasks(int argc, char **argv)
{
    monitor_task_t t[MONITOR_MAX_TASKS];
    const size_t n = monitor_get_tasks(t, MONITOR_MAX_TASKS);

    (void)argc; (void)argv;
    console_printf("%-16s %-4s %4s %8s %6s\n", "TASK", "DRM", "ÖNC", "STACK", "CPU%");
    for (size_t i = 0; i < n; i++) {
        console_printf("%-16s %-4s %4u %8lu %4u.%u\n", t[i].name, t[i].state, t[i].prio,
                       (unsigned long)t[i].stack_free, t[i].cpu_x10 / 10U, t[i].cpu_x10 % 10U);
    }
}

/** @brief heartbeat stop|start */
static void cmd_heartbeat(int argc, char **argv)
{
    if (argc != 2 || (strcmp(argv[1], "stop") != 0 && strcmp(argv[1], "start") != 0)) {
        console_printf("Kullanım: heartbeat stop|start (şu an: %s)\n",
                       heartbeat_is_enabled() ? "çalışıyor" : "durdu");
        return;
    }
    if (!heartbeat_set_enabled(strcmp(argv[1], "start") == 0)) {
        console_printf("Heartbeat LED'i şu an bir script tarafından kullanılıyor\n");
        return;
    }
    console_printf("Heartbeat %s\n", heartbeat_is_enabled() ? "başlatıldı" : "durduruldu (LED serbest)");
}

/** @brief passwd: kendi şifresini değiştirir. */
static void cmd_passwd(int argc, char **argv)
{
    char old_pass[USER_PASS_MAX + 2], p1[USER_PASS_MAX + 2], p2[USER_PASS_MAX + 2];
    user_info_t info;
    app_err_t err;

    (void)argc; (void)argv;
    console_printf("Mevcut şifre: ");
    if (console_read_line(old_pass, sizeof old_pass, true, 60000U) < 0) {
        return;
    }
    if (!userdb_verify(s_sess.user, old_pass, &info)) {
        console_printf("Mevcut şifre hatalı\n");
        goto out;
    }
    console_printf("Yeni şifre: ");
    if (console_read_line(p1, sizeof p1, true, 60000U) < 0) {
        goto out;
    }
    console_printf("Yeni şifre (tekrar): ");
    if (console_read_line(p2, sizeof p2, true, 60000U) < 0) {
        goto out;
    }
    if (strcmp(p1, p2) != 0) {
        console_printf("Yeni şifreler eşleşmiyor\n");
        goto out;
    }
    err = userdb_set_pass(s_sess.user, p1);
    console_printf("%s\n", app_ok(err) ? "Şifre değiştirildi" : err.msg);
out:
    secure_zero(old_pass, sizeof old_pass);
    secure_zero(p1, sizeof p1);
    secure_zero(p2, sizeof p2);
}


/**
 * @brief date [YYYY-MM-DD HH:MM]: saati gösterir ya da (yerel saatle) ayarlar.
 *        Ağ olmadığı için saat buradan ayarlanır.
 */
static void cmd_date(int argc, char **argv)
{
    civil_time_t c = {0};
    unsigned y, mo, d, h, mi;
    char now[20];

    if (argc == 3) {
        if (!console_require(PERM_SETTINGS)) {
            return;
        }
        if (sscanf(argv[1], "%4u-%2u-%2u", &y, &mo, &d) != 3 || sscanf(argv[2], "%2u:%2u", &h, &mi) != 2 ||
            y < 2025U || y > 2099U || mo < 1U || mo > 12U || d < 1U || d > 31U || h > 23U || mi > 59U) {
            console_printf("Biçim: date 2026-12-02 14:30\n");
            return;
        }
        c.year = (uint16_t)y; c.month = (uint8_t)mo; c.day = (uint8_t)d;
        c.hour = (uint8_t)h;  c.min = (uint8_t)mi;
        clock_set(civil_to_unix(&c) - (uint32_t)(CLOCK_TZ_OFFSET_MIN * 60));
    } else if (argc != 1) {
        console_printf("Kullanım: date [YYYY-MM-DD HH:MM]\n");
        return;
    }
    clock_format(clock_now(), now, sizeof now);
    console_printf("Saat: %s\n", clock_valid() ? now : "ayarlı değil ('date 2026-12-02 14:30')");
}

/** @brief factory: onay alıp kullanıcıları fabrika ayarına döndürür ve yeniden başlatır. */
static void cmd_factory(int argc, char **argv)
{
    char ans[8];

    (void)argc; (void)argv;
    console_printf("Kullanıcılar ve ayarlar sıfırlanacak (script'ler korunur). Emin misiniz? (evet/hayır): ");
    if (console_read_line(ans, sizeof ans, false, 30000U) <= 0 || strcmp(ans, "evet") != 0) {
        console_printf("İptal edildi\n");
        return;
    }
    factory_reset_apply();
    console_printf("Fabrika ayarları yüklendi, yeniden başlatılıyor...\n");
    vTaskDelay(pdMS_TO_TICKS(200));
    port_reset();
}

/** @brief syslog: son sistem log satırları (menü açıkken ekrana yazılmayanlar dahil). */
static void cmd_syslog(int argc, char **argv)
{
    char line[104];
    uint32_t since = 0;

    (void)argc; (void)argv;
    while (log_history_next(&since, line, sizeof line)) {
        console_printf("%s\n", line);
    }
}

/** @brief menu: BIOS tarzı menüye geçer. */
static void cmd_menu(int argc, char **argv)
{
    (void)argc; (void)argv;
    s_want_menu = true;
}

/** @brief reboot: yazılım reset'i. */
static void cmd_reboot(int argc, char **argv)
{
    (void)argc; (void)argv;
    console_printf("Yeniden başlatılıyor...\n");
    vTaskDelay(pdMS_TO_TICKS(100));
    port_reset();
}

/** @brief app (bilgi): uygulama alanının durumu. */
static void app_info_print(void)
{
    app_info_t info;
    const app_state_t st = app_slot_check(&info);

    console_printf("Uygulama alanı: 0x%08lX, %lu KB\n", (unsigned long)PORT_APP_BASE,
                   (unsigned long)(PORT_APP_SIZE / 1024U));
    console_printf("Durum         : %s\n", app_state_str(st));
    if (st == APP_VALID || st == APP_BAD_CRC) {
        console_printf("Sürüm         : %s\n", info.version);
        console_printf("Boyut / CRC   : %lu bayt / %08lX%s\n", (unsigned long)info.size,
                       (unsigned long)info.crc32, info.no_crc ? " (debug: CRC denetlenmedi)" : "");
    }
}

/** @brief "-y" verilmediyse evet/hayır onayı ister. */
static bool confirm(int argc, char **argv, const char *question)
{
    char ans[8];

    if (argc >= 3 && strcmp(argv[2], "-y") == 0) {
        return true;
    }
    console_printf("%s (evet/hayır): ", question);
    if (console_read_line(ans, sizeof ans, false, 30000U) <= 0 || strcmp(ans, "evet") != 0) {
        console_printf("İptal edildi\n");
        return false;
    }
    return true;
}

/** @brief YMODEM: konsoldan bayt okur. */
static int app_getc(uint32_t timeout_ms)
{
    return log_getc(timeout_ms);
}

/** @brief YMODEM: konsola bayt yazar. */
static void app_putc(uint8_t c)
{
    log_write_raw((const char *)&c, 1);
}

/**
 * @brief Uygulama alanını siler ve YMODEM ile imzalı .bin alır.
 *        Aktarım sırasında log susturulur ve ekrana hiçbir şey yazılmaz.
 */
static void app_update(void)
{
    static const app_slot_io_t io = { app_getc, app_putc };
    const bool was_quiet = log_is_quiet();
    app_info_t info;
    ym_result_t r;
    bool ok;

    script_engine_stop();
    console_printf("Uygulama alanı siliniyor...\n");
    port_led_set(PORT_LED_STATUS, true);
    if (app_slot_erase() != 0) {
        port_led_set(PORT_LED_STATUS, false);
        console_printf("Flash silinemedi\n");
        return;
    }
    console_printf("İmzalı uygulama .bin dosyasını YMODEM ile gönderin (%u sn bekleniyor, iptal: birkaç kez Ctrl+X)\n",
                   (unsigned)APP_YMODEM_START_S);
    vTaskDelay(pdMS_TO_TICKS(50));
    log_set_quiet(true);
    log_rx_flush();
    ok = app_slot_update(&io, APP_YMODEM_START_S, &info, &r);
    vTaskDelay(pdMS_TO_TICKS(500));     /* göndericinin son baytları */
    log_rx_flush();
    log_set_quiet(was_quiet);
    port_led_set(PORT_LED_STATUS, false);

    if (r != YM_OK) {
        console_printf("\nAktarım başarısız: %s\n", ymodem_result_str(r));
    }
    if (ok) {
        log_printf("boot: uygulama güncellendi (%s, %lu bayt)", info.version, (unsigned long)info.size);
        s_stay = false;                 /* oturum kapanınca otomatik açılış yeniden etkin */
        console_printf("\nUygulama yüklendi: %s, %lu bayt, CRC %08lX doğrulandı.\n", info.version,
                       (unsigned long)info.size, (unsigned long)info.crc32);
    } else {
        log_printf("boot: uygulama güncellemesi başarısız (%s)", app_state_str(info.state));
        console_printf("\nUygulama geçersiz: %s. Tekrar deneyin.\n", app_state_str(info.state));
    }
}

/**
 * @brief Oturumdaki kullanıcının şifresini yeniden sorar (geri alınamaz işlemler).
 * @return Şifre doğruysa true
 */
static bool reauth(void)
{
    char pass[USER_PASS_MAX + 2];
    user_info_t info;
    bool ok;

    console_printf("Şifreniz: ");
    ok = console_read_line(pass, sizeof pass, true, 60000U) > 0 && userdb_verify(s_sess.user, pass, &info);
    secure_zero(pass, sizeof pass);
    if (!ok) {
        log_printf("auth: '%s' uygulama silme için şifreyi doğrulayamadı", s_sess.user);
        console_printf("Şifre hatalı, iptal edildi\n");
    }
    return ok;
}

/** @brief Uygulama alanını siler ve sonucu loglar. */
void console_app_erase(void)
{
    const bool ok = (app_slot_erase() == 0);

    log_printf("boot: uygulama %s ('%s')", ok ? "silindi" : "silinemedi", s_sess.user);
    console_printf("%s\n", ok ? "Uygulama silindi. Bir sonraki açılışta autorun script'i (varsa) çalışır."
                               : "Flash silinemedi");
}

/** @brief app [start|update|erase] [-y]: uygulama yönetimi (her işlem ayrı yetki). */
static void cmd_app(int argc, char **argv)
{
    if (argc == 1 || strcmp(argv[1], "info") == 0) {
        if ((s_sess.perms & (PERM_FW_ANY | PERM_DASH)) != 0U || console_require(PERM_DASH)) {
            app_info_print();
        }
    } else if (strcmp(argv[1], "start") == 0) {
        if (console_require(PERM_FW_START)) {
            start_app();
        }
    } else if (strcmp(argv[1], "update") == 0) {
        if (console_require(PERM_FW_UPDATE) &&
            confirm(argc, argv, "Mevcut uygulama silinip yenisi yüklenecek. Emin misiniz?")) {
            app_update();
        }
    } else if (strcmp(argv[1], "erase") == 0) {
        /* Silme geri alınamaz: -y verilse de şifre yeniden sorulur. */
        if (console_require(PERM_FW_ERASE) && confirm(argc, argv, "Uygulama silinecek. Emin misiniz?") &&
            reauth()) {
            console_app_erase();
        }
    } else {
        console_printf("Kullanım: app [info|start|update|erase] [-y]\n");
    }
}

static void cmd_help(int argc, char **argv);

static const console_cmd_t k_base_cmds[] = {
    { "help",      0,               "help                    bu liste",                 cmd_help },
    { "menu",      0,               "menu                    BIOS tarzı menüye dön",    cmd_menu },
    { "syslog",    PERM_MONITOR,    "syslog                  son sistem log satırları", cmd_syslog },
    { "whoami",    0,               "whoami                  oturum bilgisi",           cmd_whoami },
    { "logout",    0,               "logout                  oturumu kapat",            cmd_logout },
    { "passwd",    0,               "passwd                  kendi şifreni değiştir",   cmd_passwd },
    { "sysinfo",   PERM_DASH,       "sysinfo                 sistem özeti",             cmd_sysinfo },
    { "tasks",     PERM_MONITOR,    "tasks                   FreeRTOS task tablosu",    cmd_tasks },
    { "date",      0,               "date [YYYY-MM-DD HH:MM] saati göster/ayarla",      cmd_date },
    { "heartbeat", PERM_SETTINGS,   "heartbeat stop|start    heartbeat LED'i",          cmd_heartbeat },
    { "app",       0,               "app [info|start|update|erase]  uygulama",          cmd_app },
    { "reboot",    PERM_REBOOT,     "reboot                  yeniden başlat",           cmd_reboot },
    { "factory",   PERM_FACTORY,    "factory                 fabrika ayarları",         cmd_factory },
};

/** @brief Komutu temel ve modül tablolarında arar. */
static const console_cmd_t *find_cmd(const char *name)
{
    for (size_t i = 0; i < sizeof k_base_cmds / sizeof k_base_cmds[0]; i++) {
        if (strcmp(k_base_cmds[i].name, name) == 0) {
            return &k_base_cmds[i];
        }
    }
    for (size_t i = 0; i < g_console_ext_count; i++) {
        if (strcmp(g_console_ext[i].name, name) == 0) {
            return &g_console_ext[i];
        }
    }
    return NULL;
}

/** @brief help: kullanıcının yetkisi olan komutları listeler. */
static void cmd_help(int argc, char **argv)
{
    (void)argc; (void)argv;
    console_printf("Komutlar (yalnızca yetkinizin olduğu komutlar listelenir):\n");
    for (size_t i = 0; i < sizeof k_base_cmds / sizeof k_base_cmds[0]; i++) {
        if ((k_base_cmds[i].perm & s_sess.perms) == k_base_cmds[i].perm) {
            console_printf("  %s\n", k_base_cmds[i].usage);
        }
    }
    for (size_t i = 0; i < g_console_ext_count; i++) {
        if ((g_console_ext[i].perm & s_sess.perms) == g_console_ext[i].perm) {
            console_printf("  %s\n", g_console_ext[i].usage);
        }
    }
}

/**
 * @brief Bir komut satırını yorumlar ve yetkiyi denetleyerek çalıştırır.
 */
static void execute(char *line);

/** @brief Komut metnini (kopyalayarak) çalıştırır; menü bu yolla komutları kullanır. */
void console_exec(const char *cmdline)
{
    char line[CONSOLE_LINE_MAX];

    snprintf(line, sizeof line, "%s", cmdline);
    execute(line);
}

static void execute(char *line)
{
    char *argv[CONSOLE_ARGV_MAX];
    const int argc = split_args(line, argv, CONSOLE_ARGV_MAX);
    const console_cmd_t *cmd;

    if (argc == 0) {
        return;
    }
    cmd = find_cmd(argv[0]);
    if (cmd == NULL) {
        console_printf("Bilinmeyen komut: %s ('help')\n", argv[0]);
    } else if ((cmd->perm & s_sess.perms) != cmd->perm) {
        console_printf("Yetki yok\n");
    } else {
        cmd->fn(argc, argv);
    }
}

/**
 * @brief Console task'ı: geri sayım, giriş, menü ve komut satırı döngüsü.
 */
static void console_task(void *arg)
{
    char line[CONSOLE_LINE_MAX];

    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(500));     /* açılış logları bitsin */
    boot_countdown();
    for (;;) {
        if (!s_sess.logged_in) {
            if (login_prompt() == LOGIN_IDLE) {
                boot_countdown();       /* kimse yok: uygulamaya geçmeyi yeniden dene */
            }
            s_want_menu = s_sess.logged_in;         /* girişten sonra menü açılır */
            continue;
        }
        if (s_want_menu) {
            s_want_menu = false;
            if (console_menu_run() == MENU_EXIT_LOGOUT) {
                console_logout();
                console_printf("Oturum kapatıldı\n");
                continue;
            }
            if ((s_sess.perms & PERM_CLI) == 0U) {
                s_want_menu = true;     /* yetki yoksa komut satırı yok */
                continue;
            }
            console_printf("Komut satırı. Menüye dönmek için 'menu', komutlar için 'help'.\n");
        }
        console_printf("%s@boot> ", s_sess.user);
        if (console_read_line(line, sizeof line, false, CONSOLE_IDLE_MS) < 0) {
            console_printf("\nZaman aşımı, oturum kapatıldı\n");
            memset(&s_sess, 0, sizeof s_sess);
            continue;
        }
        execute(line);
    }
}

/** @brief Console task'ını oluşturur. */
void console_start_task(bool stay)
{
    s_stay = stay;
    xTaskCreate(console_task, "Console", CONSOLE_TASK_STACK, NULL, 2, NULL);
}
