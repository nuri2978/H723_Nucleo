/**
 * @file    console.c
 * @brief   UART terminali: satır düzenleme, giriş, yetki denetimli komutlar.
 */
#include "sys/console.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "stm32h7xx_hal.h"

#include "auth/ratelimit.h"
#include "core/app_image.h"
#include "auth/user_db.h"
#include "drivers/reset_cause.h"
#if !H723_UART_ONLY
#include "drivers/ethernetif.h"
#include "net/net_manager.h"
#endif
#include "sys/clock.h"
#include "sys/console_cmds.h"
#include "sys/console_menu.h"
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
#define CONSOLE_RL_KEY       0xFFFFFFFFUL      /* rate-limit anahtarı (IP yerine) */
/* Menü çizimi ve editörün Lua sözdizimi kontrolü (ayrıştırıcı özyinelemeli) için geniş stack */
#if H723_UART_ONLY
#define CONSOLE_TASK_STACK   4096U
#else
#define CONSOLE_TASK_STACK   3072U
#endif

/** @brief Terminal oturumu. */
typedef struct {
    char        user[USER_NAME_MAX + 1];
    char        role[ROLE_NAME_MAX + 1];
    perm_mask_t perms;
    bool        logged_in;
} console_session_t;

static console_session_t s_sess;
static bool              s_want_menu;      /* CLI'dan 'menu' komutu */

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
 * @brief Kullanıcı adı/şifre sorar ve doğrular.
 */
static void login_prompt(void)
{
    char user[USER_NAME_MAX + 2];
    char pass[USER_PASS_MAX + 2];
    user_info_t info;
    uint32_t wait;

#if H723_UART_ONLY
    console_printf("\nH723 UART terminali (demo) - giriş: ");
#else
    console_printf("\nH723 konsol - giriş: ");
#endif
    if (console_read_line(user, sizeof user, false, portMAX_DELAY) <= 0) {
        return;
    }
    console_printf("Şifre: ");
    if (console_read_line(pass, sizeof pass, true, 60000U) < 0) {
        return;
    }

    wait = ratelimit_check(CONSOLE_RL_KEY);
    if (wait > 0U) {
        console_printf("Çok fazla hatalı deneme, %lu sn bekleyin\n", (unsigned long)wait);
        secure_zero(pass, sizeof pass);
        return;
    }
    const bool ok = userdb_verify(user, pass, &info);
    secure_zero(pass, sizeof pass);
    if (!ok) {
        ratelimit_fail(CONSOLE_RL_KEY);
        log_printf("auth: hatalı konsol girişi '%s'", user);
        console_printf("Kullanıcı adı veya şifre hatalı\n");
        return;
    }
    ratelimit_success(CONSOLE_RL_KEY);
    userdb_touch_login(info.name);
    strcpy(s_sess.user, info.name);
    strcpy(s_sess.role, info.role);
    s_sess.perms = userdb_role_perms(info.role);
    s_sess.logged_in = true;
    console_printf("Hoş geldin %s (%s). Komutlar için 'help'.\n", s_sess.user, s_sess.role);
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
    console_printf("Firmware : %s (%s)\n", FW_VERSION, FW_BUILD_DATE);
    console_printf("CPU      : %lu MHz, yük %%%u.%u\n",
                   (unsigned long)(SystemCoreClock / 1000000UL), sys.cpu_x10 / 10U, sys.cpu_x10 % 10U);
    console_printf("Sıcaklık : %ld.%ld C, VDDA %lu mV\n", (long)(sys.temp_x10 / 10),
                   (long)labs(sys.temp_x10 % 10), (unsigned long)sys.vdda_mv);
    console_printf("Heap     : %u / %u bayt boş (en düşük %u)\n", (unsigned)xPortGetFreeHeapSize(),
                   (unsigned)configTOTAL_HEAP_SIZE, (unsigned)xPortGetMinimumEverFreeHeapSize());
    console_printf("Çalışma  : %lug %02lu:%02lu:%02lu, reset: %s\n", (unsigned long)(up / 86400U),
                   (unsigned long)(up % 86400U / 3600U), (unsigned long)(up % 3600U / 60U),
                   (unsigned long)(up % 60U), reset_cause_str());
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
        console_printf("LD1 şu an bir script tarafından kullanılıyor\n");
        return;
    }
    console_printf("Heartbeat %s\n", heartbeat_is_enabled() ? "başlatıldı" : "durduruldu (LD1 serbest)");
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

#if !H723_UART_ONLY
/** @brief users: kullanıcı listesi. */
static void cmd_users(int argc, char **argv)
{
    user_info_t u[USER_MAX_COUNT];
    const size_t n = userdb_list(u, USER_MAX_COUNT);
    char last[20];

    (void)argc; (void)argv;
    for (size_t i = 0; i < n; i++) {
        clock_format(u[i].last_login, last, sizeof last);
        console_printf("%-16s %-9s %s\n", u[i].name, u[i].role, last);
    }
}

/** @brief net: ağ durumu. */
static void cmd_net(int argc, char **argv)
{
    net_status_t st;
    char ip[16], mask[16], gw[16], dns[16], mac[18];

    (void)argc; (void)argv;
    net_get_status(&st);
    fmt_ip(st.ip, ip, sizeof ip);
    fmt_ip(st.mask, mask, sizeof mask);
    fmt_ip(st.gw, gw, sizeof gw);
    fmt_ip(st.dns, dns, sizeof dns);
    fmt_mac(st.mac, mac, sizeof mac);
    console_printf("Mod  : %s\nLink : %s %u Mbps %s\nMAC  : %s\nIP   : %s / %s\nGW   : %s\nDNS  : %s\n",
                   st.mode == NET_MODE_DHCP ? "DHCP" : "Statik", st.link.up ? "bağlı" : "yok",
                   st.link.speed_mbps, st.link.full_duplex ? "Full" : "Half", mac, ip, mask, gw, dns);
}

/** @brief eth: Ethernet sürücüsü teşhis sayaçları ve register'ları. */
static void cmd_eth(int argc, char **argv)
{
    eth_diag_t d;

    (void)argc; (void)argv;
    ethernetif_diag(&d);
    console_printf("RX çerçeve %lu, TX çerçeve %lu, TX zaman aşımı %lu, TX hata %lu\n",
                   (unsigned long)d.rx_frames, (unsigned long)d.tx_frames,
                   (unsigned long)d.tx_timeouts, (unsigned long)d.tx_errors);
    console_printf("RX havuz boş %lu, havuz tükenmesi %lu, link değişimi %lu\n",
                   (unsigned long)d.rx_pool_free, (unsigned long)d.rx_alloc_fail,
                   (unsigned long)d.link_changes);
    console_printf("DMA hata %lu (son 0x%08lX), kurtarma %lu, HAL durum %lu\n",
                   (unsigned long)d.dma_errors, (unsigned long)d.last_dma_error,
                   (unsigned long)d.recoveries, (unsigned long)d.hal_state);
    console_printf("DMACSR 0x%08lX DMADSR 0x%08lX DMACIER 0x%08lX MACCR 0x%08lX\n",
                   (unsigned long)d.dmacsr, (unsigned long)d.dmadsr, (unsigned long)d.dmacier,
                   (unsigned long)d.maccr);
    console_printf("MMC: RX unicast %lu, RX CRC hata %lu, TX iyi %lu\n",
                   (unsigned long)d.mmc_rx_unicast, (unsigned long)d.mmc_rx_crc_err,
                   (unsigned long)d.mmc_tx_good);
}

#endif /* !H723_UART_ONLY */

/**
 * @brief date [YYYY-MM-DD HH:MM]: saati gösterir ya da (yerel saatle) ayarlar.
 *        UART demosunda SNTP olmadığı için saat buradan ayarlanır.
 */
static void cmd_date(int argc, char **argv)
{
    civil_time_t c = {0};
    unsigned y, mo, d, h, mi;
    char now[20];

    if (argc == 3) {
        if ((s_sess.perms & PERM_USERS) == 0U) {
            console_printf("Saati yalnızca 'users' yetkisi olan ayarlayabilir\n");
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
    NVIC_SystemReset();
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
    NVIC_SystemReset();
}

/** @brief update: bootloader'a geçip YMODEM ile yeni firmware bekler. */
static void cmd_update(int argc, char **argv)
{
    (void)argc; (void)argv;
#if H723_WITH_BOOTLOADER
    console_printf("Bootloader'a geçiliyor; menüden 'y' ile YMODEM gönderin...\n");
    vTaskDelay(pdMS_TO_TICKS(100));     /* çıktı UART'tan çıksın */
#endif
    if (!app_request_update()) {
        console_printf("Bu derleme bootloader'sız (H723_WITH_BOOTLOADER=OFF)\n");
    }
}

static void cmd_help(int argc, char **argv);

static const console_cmd_t k_base_cmds[] = {
    { "help",      0,               "help                    bu liste",                 cmd_help },
    { "menu",      0,               "menu                    BIOS tarzı menüye dön",    cmd_menu },
    { "syslog",    PERM_DASH,       "syslog                  son sistem log satırları", cmd_syslog },
    { "whoami",    0,               "whoami                  oturum bilgisi",           cmd_whoami },
    { "logout",    0,               "logout                  oturumu kapat",            cmd_logout },
    { "passwd",    0,               "passwd                  kendi şifreni değiştir",   cmd_passwd },
    { "sysinfo",   PERM_DASH,       "sysinfo                 sistem özeti",             cmd_sysinfo },
    { "tasks",     PERM_DASH,       "tasks                   FreeRTOS task tablosu",    cmd_tasks },
    { "date",      0,               "date [YYYY-MM-DD HH:MM] saati göster/ayarla",      cmd_date },
    { "heartbeat", PERM_SCRIPT_RUN, "heartbeat stop|start    LD1 yeşil LED",            cmd_heartbeat },
#if !H723_UART_ONLY
    { "net",       PERM_NET,        "net",                   cmd_net },
    { "eth",       PERM_NET,        "eth (Ethernet teşhis)", cmd_eth },
    { "users",     PERM_USERS,      "users",                 cmd_users },
#endif
    { "reboot",    PERM_USERS,      "reboot                  yeniden başlat",           cmd_reboot },
    { "factory",   PERM_USERS,      "factory                 fabrika ayarları",         cmd_factory },
    { "update",    PERM_USERS,      "update                  firmware güncelle (YMODEM)", cmd_update },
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
 * @brief Console task'ı: giriş yoksa sorar, varsa komut bekler.
 */
static void console_task(void *arg)
{
    char line[CONSOLE_LINE_MAX];

    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(500));     /* açılış logları bitsin */
    for (;;) {
        if (!s_sess.logged_in) {
            login_prompt();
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
            console_printf("Komut satırı. Menüye dönmek için 'menu', komutlar için 'help'.\n");
        }
        console_printf("%s@h723> ", s_sess.user);
        if (console_read_line(line, sizeof line, false, CONSOLE_IDLE_MS) < 0) {
            console_printf("\nZaman aşımı, oturum kapatıldı\n");
            memset(&s_sess, 0, sizeof s_sess);
            continue;
        }
        execute(line);
    }
}

/** @brief Console task'ını oluşturur. */
void console_start_task(void)
{
    xTaskCreate(console_task, "Console", CONSOLE_TASK_STACK, NULL, 2, NULL);
}
