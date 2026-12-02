/**
 * @file    console_ui.c
 * @brief   ANSI terminal ekran katmanı ve BIOS tarzı diyaloglar.
 *
 * Çıkış yalnızca Console task'ından yapılır; satır önbelleği sayesinde yeniden
 * çizimde yalnızca değişen satırlar UART'a gönderilir (115200 baud'da her
 * tam ekran ~0,2 sn sürdüğü için önemlidir).
 */
#include "console/console_ui.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "sys/log.h"

#define ESC_WAIT_MS   30U           /* ESC'den sonra dizinin devamı için bekleme */
#define ROW_CACHE_MAX 640U
#define DLG_TEXT_MAX  4U            /* mesaj kutusunda en fazla satır */

static char s_cache[UI_ROWS + 1U][ROW_CACHE_MAX];
static bool s_prev_cr;

/* ======================================================================== */
/*  Çıkış                                                                     */
/* ======================================================================== */

/** @brief Ham metin yazar. */
void ui_out(const char *s)
{
    log_write_raw(s, (unsigned)strlen(s));
}

/** @brief Biçimli ham metin yazar. */
void ui_outf(const char *fmt, ...)
{
    char buf[512];
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n > 0) {
        log_write_raw(buf, (unsigned)((size_t)n < sizeof buf ? (size_t)n : sizeof buf - 1U));
    }
}

/** @brief İmleci konumlandırır. */
void ui_goto(unsigned row, unsigned col)
{
    ui_outf("\x1b[%u;%uH", row, col);
}

/** @brief İmleci gösterir/gizler. */
void ui_cursor(bool show)
{
    ui_out(show ? "\x1b[?25h" : "\x1b[?25l");
}

/** @brief s ANSI CSI dizisinin başındaysa dizinin uzunluğunu döndürür, değilse 0. */
static size_t csi_len(const char *s)
{
    size_t n = 2;

    if (s[0] != '\x1b' || s[1] != '[') {
        return 0;
    }
    while (s[n] != '\0' && !((unsigned char)s[n] >= 0x40U && (unsigned char)s[n] <= 0x7EU)) {
        n++;
    }
    return (s[n] != '\0') ? n + 1U : n;
}

/** @brief Ekran genişliği. */
size_t ui_cols(const char *s)
{
    size_t cols = 0;

    while (*s != '\0') {
        const size_t esc = csi_len(s);
        if (esc > 0U) {
            s += esc;
            continue;
        }
        if (((unsigned char)*s & 0xC0U) != 0x80U) {
            cols++;
        }
        s++;
    }
    return cols;
}

/** @brief Genişliğe kırpar/doldurur. */
char *ui_fit(char *dst, size_t cap, const char *src, size_t width)
{
    size_t o = 0, cols = 0;

    while (*src != '\0' && o + 1U < cap) {
        const size_t esc = csi_len(src);
        if (esc > 0U) {
            if (o + esc >= cap) {
                break;
            }
            memcpy(dst + o, src, esc);
            o += esc;
            src += esc;
            continue;
        }
        const bool lead = ((unsigned char)*src & 0xC0U) != 0x80U;
        if (lead && cols == width) {
            break;
        }
        if (lead) {
            cols++;
        }
        dst[o++] = *src++;
    }
    while (cols < width && o + 1U < cap) {
        dst[o++] = ' ';
        cols++;
    }
    dst[o] = '\0';
    return dst;
}

/** @brief Önbellekli satır çizimi. */
void ui_row(unsigned row, const char *content)
{
    if (row == 0U || row > UI_ROWS) {
        return;
    }
    if (strncmp(s_cache[row], content, ROW_CACHE_MAX - 1U) == 0) {
        return;
    }
    snprintf(s_cache[row], ROW_CACHE_MAX, "%s", content);
    ui_goto(row, 1);
    ui_out(content);
}

/** @brief Önbelleği geçersiz kılar. */
void ui_invalidate(void)
{
    for (unsigned i = 0; i <= UI_ROWS; i++) {
        s_cache[i][0] = '\0';
    }
}

/** @brief Ekranı temizler. */
void ui_clear(void)
{
    ui_out(UI_BASE "\x1b[2J\x1b[H");
    ui_invalidate();
}

/* ======================================================================== */
/*  Klavye                                                                    */
/* ======================================================================== */

/**
 * @brief ESC'den sonra gelen "[..." ya da "O..." dizisini çözer.
 */
static int decode_escape(void)
{
    int c = log_getc(ESC_WAIT_MS);
    int num = 0;

    if (c != '[' && c != 'O') {
        return KEY_ESC;                     /* tek başına ESC */
    }
    c = log_getc(ESC_WAIT_MS);
    switch (c) {
    case 'A': return KEY_UP;
    case 'B': return KEY_DOWN;
    case 'C': return KEY_RIGHT;
    case 'D': return KEY_LEFT;
    case 'H': return KEY_HOME;
    case 'F': return KEY_END;
    default:  break;
    }
    while (c >= '0' && c <= '9') {          /* "3~", "15~" gibi diziler */
        num = num * 10 + (c - '0');
        c = log_getc(ESC_WAIT_MS);
    }
    if (c != '~') {
        return KEY_ESC;
    }
    switch (num) {
    case 1: case 7: return KEY_HOME;
    case 4: case 8: return KEY_END;
    case 3:  return KEY_DEL;
    case 5:  return KEY_PGUP;
    case 6:  return KEY_PGDN;
    case 15: return KEY_F5;
    default: return KEY_NONE;
    }
}

/** @brief Tuş okur. */
int ui_key(uint32_t timeout_ms)
{
    for (;;) {
        const int c = log_getc(timeout_ms);

        if (c < 0) {
            return KEY_NONE;
        }
        if (c == '\n' && s_prev_cr) {       /* CRLF'in LF'i */
            s_prev_cr = false;
            continue;
        }
        s_prev_cr = (c == '\r');
        switch (c) {
        case '\r': case '\n': return KEY_ENTER;
        case 0x08: case 0x7F: return KEY_BS;
        case '\t':            return KEY_TAB;
        case 0x1B: {
            const int k = decode_escape();
            if (k == KEY_NONE) {
                continue;                   /* tanınmayan diziyi yut */
            }
            return k;
        }
        default:              return c;
        }
    }
}

/* ======================================================================== */
/*  Diyaloglar                                                                */
/* ======================================================================== */

/** @brief Kutunun tek satırı: kenarlar ve içerik. */
static void box_line(unsigned row, unsigned col, unsigned w, const char *content, const char *color)
{
    char fit[ROW_CACHE_MAX];

    ui_goto(row, col);
    ui_outf(UI_BOX "│%s%s" UI_BOX "│", color, ui_fit(fit, sizeof fit, content, w - 2U));
}

/**
 * @brief Ortalanmış boş kutu çizer.
 * @return Kutunun ilk iç satırı
 */
static unsigned box_draw(unsigned h, unsigned w, const char *title, unsigned *col_out)
{
    const unsigned top = (UI_ROWS - h) / 2U + 1U;
    const unsigned col = (UI_W - w) / 2U + 1U;
    char line[ROW_CACHE_MAX];
    char t[96];
    size_t o = 0;

    /* üst kenar: ┌─ Başlık ──┐ */
    snprintf(t, sizeof t, " %s ", title);
    o += (size_t)snprintf(line + o, sizeof line - o, UI_BOX "┌─" UI_BOXT "%s" UI_BOX, t);
    for (size_t i = ui_cols(t) + 1U; i < w - 2U && o + 4U < sizeof line; i++) {
        o += (size_t)snprintf(line + o, sizeof line - o, "─");
    }
    snprintf(line + o, sizeof line - o, "┐");
    ui_goto(top, col);
    ui_out(line);
    for (unsigned r = 1; r + 1U < h; r++) {
        box_line(top + r, col, w, "", UI_BOX);
    }
    o = 0;
    o += (size_t)snprintf(line + o, sizeof line - o, UI_BOX "└");
    for (unsigned i = 0; i < w - 2U && o + 4U < sizeof line; i++) {
        o += (size_t)snprintf(line + o, sizeof line - o, "─");
    }
    snprintf(line + o, sizeof line - o, "┘");
    ui_goto(top + h - 1U, col);
    ui_out(line);
    ui_invalidate();                        /* altındaki satırlar artık farklı */
    *col_out = col;
    return top + 1U;
}

/**
 * @brief Metni kelime sınırlarından width sütunluk satırlara böler.
 * @return Satır sayısı
 */
static unsigned wrap_text(const char *text, unsigned width, char lines[][96], unsigned max)
{
    unsigned n = 0;

    while (*text != '\0' && n < max) {
        size_t o = 0, cols = 0, last_space = 0;
        const char *p = text, *cut = NULL;

        while (*p != '\0' && *p != '\n' && o + 1U < 96U) {
            const bool lead = ((unsigned char)*p & 0xC0U) != 0x80U;
            if (lead && cols == width) {
                break;
            }
            if (*p == ' ') {
                last_space = o;
                cut = p;
            }
            lines[n][o++] = *p++;
            if (lead) {
                cols++;
            }
        }
        if (*p != '\0' && *p != '\n' && cut != NULL) {   /* kelime ortasından bölme */
            o = last_space;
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

/** @brief Mesaj kutusu. */
void ui_msg(const char *title, const char *text)
{
    char lines[DLG_TEXT_MAX][96];
    const unsigned w = 56;
    const unsigned n = wrap_text(text, w - 4U, lines, DLG_TEXT_MAX);
    unsigned col;
    const unsigned top = box_draw(n + 4U, w, title, &col);
    char buf[100];

    ui_cursor(false);
    for (unsigned i = 0; i < n; i++) {
        snprintf(buf, sizeof buf, " %.95s", lines[i]);
        box_line(top + i, col, w, buf, UI_BOX);
    }
    ui_goto(top + n + 1U, col + w / 2U - 5U);
    ui_out(UI_BOXSEL "[ Tamam ]" UI_BOX);
    while (ui_key(60000U) == KEY_NONE) { }
}

/** @brief Evet/Hayır kutusu. */
bool ui_confirm(const char *title, const char *text)
{
    char lines[DLG_TEXT_MAX][96];
    const unsigned w = 56;
    const unsigned n = wrap_text(text, w - 4U, lines, DLG_TEXT_MAX);
    unsigned col;
    const unsigned top = box_draw(n + 4U, w, title, &col);
    bool yes = false;
    char buf[100];

    ui_cursor(false);
    for (unsigned i = 0; i < n; i++) {
        snprintf(buf, sizeof buf, " %.95s", lines[i]);
        box_line(top + i, col, w, buf, UI_BOX);
    }
    for (;;) {
        ui_goto(top + n + 1U, col + w / 2U - 10U);
        ui_outf("%s[ Evet ]" UI_BOX "    %s[ Hayır ]" UI_BOX, yes ? UI_BOXSEL : UI_BOX, yes ? UI_BOX : UI_BOXSEL);
        const int k = ui_key(60000U);
        if (k == KEY_LEFT || k == KEY_RIGHT || k == KEY_TAB) {
            yes = !yes;
        } else if (k == 'e' || k == 'E') {
            return true;
        } else if (k == 'h' || k == 'H' || k == KEY_ESC || k == KEY_NONE) {
            return false;
        } else if (k == KEY_ENTER) {
            return yes;
        }
    }
}

/** @brief Tek satırlık metin girişi. */
bool ui_input(const char *title, const char *prompt, char *buf, size_t cap, bool hidden)
{
    const unsigned w = 60, field = w - 6U;
    unsigned col;
    const unsigned top = box_draw(6, w, title, &col);
    size_t len = strlen(buf);
    char shown[ROW_CACHE_MAX];

    char ptxt[100];

    snprintf(ptxt, sizeof ptxt, " %s", prompt);
    box_line(top, col, w, ptxt, UI_BOX);
    ui_cursor(true);
    for (;;) {
        /* Alan: metnin son (field-1) sütunu görünür */
        size_t start = 0, o = 0;
        if (hidden) {
            for (size_t i = 0; i < len && o + 1U < sizeof shown; i++) {
                if (((unsigned char)buf[i] & 0xC0U) != 0x80U) {
                    shown[o++] = '*';
                }
            }
            shown[o] = '\0';
        } else {
            snprintf(shown, sizeof shown, "%s", buf);
        }
        while (ui_cols(shown + start) > field - 1U) {
            start++;
            while (((unsigned char)shown[start] & 0xC0U) == 0x80U) {
                start++;
            }
        }
        char fit[ROW_CACHE_MAX];
        ui_goto(top + 2U, col + 2U);
        ui_outf(UI_BOXSEL " %s" UI_BOX, ui_fit(fit, sizeof fit, shown + start, field));
        ui_goto(top + 2U, col + 3U + (unsigned)ui_cols(shown + start));

        const int k = ui_key(120000U);
        if (k == KEY_ENTER) {
            ui_cursor(false);
            return true;
        }
        if (k == KEY_ESC || k == KEY_NONE || k == KEY_CTRL('c')) {
            ui_cursor(false);
            return false;
        }
        if (k == KEY_BS && len > 0U) {
            do {
                len--;
            } while (len > 0U && ((unsigned char)buf[len] & 0xC0U) == 0x80U);
            buf[len] = '\0';
        } else if (k >= 0x20 && k <= 0xFF && k != 0x7F && len + 1U < cap) {
            buf[len++] = (char)k;
            buf[len] = '\0';
        }
    }
}

/** @brief Seçim listesi. */
int ui_popup(const char *title, const char *const *items, int n, int sel)
{
    unsigned w = (unsigned)ui_cols(title) + 8U;
    unsigned col;
    unsigned top;

    for (int i = 0; i < n; i++) {
        const unsigned c = (unsigned)ui_cols(items[i]) + 6U;
        w = (c > w) ? c : w;
    }
    w = (w > 70U) ? 70U : w;
    top = box_draw((unsigned)n + 2U, w, title, &col);
    ui_cursor(false);
    if (sel < 0 || sel >= n) {
        sel = 0;
    }
    for (;;) {
        for (int i = 0; i < n; i++) {
            char buf[96];
            snprintf(buf, sizeof buf, " %s", items[i]);
            box_line(top + (unsigned)i, col, w, buf, i == sel ? UI_BOXSEL : UI_BOX);
        }
        const int k = ui_key(120000U);
        if (k == KEY_UP) {
            sel = (sel > 0) ? sel - 1 : n - 1;
        } else if (k == KEY_DOWN || k == KEY_TAB) {
            sel = (sel + 1 < n) ? sel + 1 : 0;
        } else if (k == KEY_ENTER) {
            return sel;
        } else if (k == KEY_ESC || k == KEY_NONE) {
            return -1;
        }
    }
}

/** @brief İşaretlenebilir liste. */
bool ui_checklist(const char *title, const char *const *items, int n, uint32_t *mask)
{
    unsigned w = (unsigned)ui_cols(title) + 8U;
    unsigned col;
    unsigned top;
    int sel = 0;

    for (int i = 0; i < n; i++) {
        const unsigned c = (unsigned)ui_cols(items[i]) + 10U;
        w = (c > w) ? c : w;
    }
    w = (w > 70U) ? 70U : w;
    top = box_draw((unsigned)n + 4U, w, title, &col);
    ui_cursor(false);
    for (;;) {
        char buf[96];
        for (int i = 0; i < n; i++) {
            snprintf(buf, sizeof buf, " [%c] %s", (*mask & (1UL << i)) != 0U ? 'x' : ' ', items[i]);
            box_line(top + (unsigned)i, col, w, buf, i == sel ? UI_BOXSEL : UI_BOX);
        }
        box_line(top + (unsigned)n + 1U, col, w, "     [ Kaydet ]",
                 sel == n ? UI_BOXSEL : UI_BOX);
        const int k = ui_key(120000U);
        if (k == KEY_UP) {
            sel = (sel > 0) ? sel - 1 : n;
        } else if (k == KEY_DOWN || k == KEY_TAB) {
            sel = (sel < n) ? sel + 1 : 0;
        } else if ((k == KEY_ENTER || k == ' ') && sel < n) {
            *mask ^= (1UL << sel);
        } else if (k == KEY_ENTER && sel == n) {
            return true;
        } else if (k == KEY_ESC || k == KEY_NONE) {
            return false;
        }
    }
}

/** @brief Düz çıktı ekranına geçer. */
void ui_text_begin(const char *title)
{
    char fit[ROW_CACHE_MAX];
    char t[160];

    snprintf(t, sizeof t, " %s", title);
    ui_out(UI_RESET "\x1b[2J\x1b[H");
    ui_outf(UI_TITLE "%s" UI_RESET "\r\n\r\n", ui_fit(fit, sizeof fit, t, UI_W));
    ui_cursor(true);
    ui_invalidate();
}

/** @brief Düz çıktı ekranını bitirir. */
void ui_text_end(void)
{
    ui_out("\r\n" UI_TITLE " Menüye dönmek için bir tuşa basın " UI_RESET);
    ui_cursor(false);
    while (ui_key(600000U) == KEY_NONE) { }
}
