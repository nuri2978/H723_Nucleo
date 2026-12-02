/**
 * @file    console_editor.c
 * @brief   Terminalde tam ekran Lua script editörü.
 *
 * Metin tek bir buffer'da (en fazla 16 KB) tutulur; satır/sütun hesapları her
 * seferinde taranarak yapılır (16 KB için ihmal edilebilir). Ekran satır
 * önbelleğiyle çizildiği için bir karakter yazıldığında yalnızca o satır ve
 * durum çubuğu UART'a gönderilir. Yapıştırmada bekleyen tüm baytlar işlenip
 * ekran bir kez çizilir; böylece 115200 baud'da veri kaybolmaz.
 */
#include "console/console_editor.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"

#include "lauxlib.h"
#include "lua.h"

#include "auth/perm.h"
#include "script/script_host.h"
#include "console/console.h"
#include "console/console_ui.h"
#include "sys/log.h"

#define ED_TOP        2U                    /* ilk metin satırı */
#define ED_LINES      (UI_ROWS - 2U)        /* görünen satır sayısı (21) */
#define ED_GUTTER     5U                    /* "1234 " */
#define ED_TEXT_W     (UI_W - ED_GUTTER)
#define ED_PAGE       (ED_LINES - 1U)
#define ED_IDLE_MS    (30U * 60U * 1000U)
#define ED_TAB        "    "
#define CHECK_MEM_MAX (48U * 1024U)         /* sözdizimi kontrolü bellek sınırı */

/** @brief Editör durumu. */
typedef struct {
    char         *buf;
    size_t        len;
    size_t        cur;          /* imleç (bayt ofseti) */
    size_t        top;          /* ekrandaki ilk satır */
    size_t        hscroll;      /* yatay kaydırma (sütun) */
    size_t        want_col;     /* dikey harekette korunacak sütun */
    bool          modified;
    bool          is_new;
    bool          fed;          /* sözdizimi kontrolü: buffer okuyucuya verildi mi */
    script_meta_t meta;
    char          status[96];
    bool          status_err;
} editor_t;

/* ======================================================================== */
/*  Metin konumları                                                           */
/* ======================================================================== */

/** @brief UTF-8 devam baytı mı? */
static bool is_cont(char c)
{
    return ((unsigned char)c & 0xC0U) == 0x80U;
}

/** @brief off'un bulunduğu satırın başı. */
static size_t line_start(const editor_t *e, size_t off)
{
    while (off > 0U && e->buf[off - 1U] != '\n') {
        off--;
    }
    return off;
}

/** @brief off'un bulunduğu satırın sonu ('\n' konumu ya da metin sonu). */
static size_t line_end(const editor_t *e, size_t off)
{
    while (off < e->len && e->buf[off] != '\n') {
        off++;
    }
    return off;
}

/** @brief off'un satır numarası (0'dan). */
static size_t line_of(const editor_t *e, size_t off)
{
    size_t n = 0;

    for (size_t i = 0; i < off; i++) {
        n += (e->buf[i] == '\n') ? 1U : 0U;
    }
    return n;
}

/** @brief Toplam satır sayısı. */
static size_t line_count(const editor_t *e)
{
    return line_of(e, e->len) + 1U;
}

/** @brief n. satırın başlangıç ofseti (yoksa metin sonu). */
static size_t line_offset(const editor_t *e, size_t n)
{
    size_t off = 0;

    while (n > 0U && off < e->len) {
        if (e->buf[off++] == '\n') {
            n--;
        }
    }
    return off;
}

/** @brief off'un sütunu (karakter sayısı). */
static size_t col_of(const editor_t *e, size_t off)
{
    size_t col = 0;

    for (size_t i = line_start(e, off); i < off; i++) {
        col += is_cont(e->buf[i]) ? 0U : 1U;
    }
    return col;
}

/** @brief Satır başı ls'den itibaren col. karakterin ofseti (satır sonunda durur). */
static size_t off_at_col(const editor_t *e, size_t ls, size_t col)
{
    size_t off = ls;

    while (off < e->len && e->buf[off] != '\n' && col > 0U) {
        off++;
        while (off < e->len && is_cont(e->buf[off])) {
            off++;
        }
        col--;
    }
    return off;
}

/** @brief Sonraki karakterin ofseti. */
static size_t next_char(const editor_t *e, size_t off)
{
    if (off < e->len) {
        off++;
        while (off < e->len && is_cont(e->buf[off])) {
            off++;
        }
    }
    return off;
}

/** @brief Önceki karakterin ofseti. */
static size_t prev_char(const editor_t *e, size_t off)
{
    if (off > 0U) {
        off--;
        while (off > 0U && is_cont(e->buf[off])) {
            off--;
        }
    }
    return off;
}

/* ======================================================================== */
/*  Düzenleme                                                                 */
/* ======================================================================== */

/** @brief Durum çubuğu mesajı. */
static void set_status(editor_t *e, bool err, const char *msg)
{
    snprintf(e->status, sizeof e->status, "%s", msg);
    e->status_err = err;
}

/** @brief İmlece metin ekler. */
static bool insert(editor_t *e, const char *s, size_t n)
{
    if (e->len + n > SCRIPT_SRC_MAX) {
        set_status(e, true, "16 KB sınırına ulaşıldı");
        return false;
    }
    memmove(e->buf + e->cur + n, e->buf + e->cur, e->len - e->cur);
    memcpy(e->buf + e->cur, s, n);
    e->len += n;
    e->cur += n;
    e->modified = true;
    return true;
}

/** @brief [from, to) aralığını siler; imleç from'a gider. */
static void erase(editor_t *e, size_t from, size_t to)
{
    if (to <= from) {
        return;
    }
    memmove(e->buf + from, e->buf + to, e->len - to);
    e->len -= to - from;
    e->cur = from;
    e->modified = true;
}

/** @brief Yeni satır + (yazarken) önceki satırın girintisi. */
static void newline(editor_t *e)
{
    const size_t ls = line_start(e, e->cur);
    size_t indent = 0;

    if (!insert(e, "\n", 1)) {
        return;
    }
    if (log_rx_pending()) {
        return;                             /* yapıştırma: girinti zaten metinde */
    }
    while (ls + indent < e->len && (e->buf[ls + indent] == ' ' || e->buf[ls + indent] == '\t') &&
           ls + indent < e->cur - 1U) {
        indent++;
    }
    if (indent > 0U) {
        char sp[32];
        indent = (indent > sizeof sp) ? sizeof sp : indent;
        memcpy(sp, e->buf + ls, indent);
        (void)insert(e, sp, indent);
    }
}

/** @brief İmlecin satırını siler. */
static void delete_line(editor_t *e)
{
    const size_t ls = line_start(e, e->cur);
    size_t le = line_end(e, e->cur);

    if (le < e->len) {
        le++;                               /* '\n' dahil */
    } else if (ls > 0U) {
        erase(e, ls - 1U, le);              /* son satır: önceki '\n'i sil */
        e->cur = line_start(e, e->cur);
        return;
    }
    erase(e, ls, le);
}

/** @brief Dikey hareket: satır değiştirip istenen sütunu korur. */
static void move_vert(editor_t *e, long delta)
{
    const size_t line = line_of(e, e->cur);
    const size_t total = line_count(e);
    long target = (long)line + delta;

    if (target < 0) {
        target = 0;
    }
    if ((size_t)target >= total) {
        target = (long)total - 1;
    }
    e->cur = off_at_col(e, line_offset(e, (size_t)target), e->want_col);
}

/* ======================================================================== */
/*  Sözdizimi kontrolü ve kayıt                                               */
/* ======================================================================== */

/** @brief Kontrol için bellek ayırıcı (sınırlı; ScriptTask'ı aç bırakmasın). */
static void *check_alloc(void *ud, void *ptr, size_t osize, size_t nsize)
{
    size_t *used = ud;
    void *p;

    if (ptr == NULL) {
        osize = 0;
    }
    if (nsize == 0U) {
        free(ptr);
        *used -= osize;
        return NULL;
    }
    if (nsize > osize && *used + (nsize - osize) > CHECK_MEM_MAX) {
        return NULL;
    }
    p = realloc(ptr, nsize);
    if (p != NULL) {
        *used = *used - osize + nsize;
    }
    return p;
}

/** @brief lua_load okuyucusu: tüm buffer'ı tek parça verir. */
static const char *check_reader(lua_State *L, void *ud, size_t *size)
{
    editor_t *e = ud;

    (void)L;
    if (e->len == 0U || e->fed) {
        *size = 0;
        return NULL;
    }
    e->fed = true;                          /* ikinci çağrıda bitir */
    *size = e->len;
    return e->buf;
}

/**
 * @brief Kodu derleyerek sözdizimini kontrol eder (çalıştırmaz).
 * @return Hata yoksa 0; hata varsa satır numarası (bilinmiyorsa -1) ve status'a mesaj
 */
static long syntax_check(editor_t *e)
{
    size_t used = 0;
    char chunk[SCRIPT_NAME_MAX + 2];
    lua_State *L = lua_newstate(check_alloc, &used);
    long line = 0;
    int r;

    if (L == NULL) {
        return 0;                           /* bellek yok: kontrol atlanır */
    }
    snprintf(chunk, sizeof chunk, "=%s", e->meta.name);
    e->fed = false;
    r = lua_load(L, check_reader, e, chunk, "t");
    if (r == LUA_ERRSYNTAX) {
        const char *msg = lua_tostring(L, -1);
        const char *p = (msg != NULL) ? strchr(msg, ':') : NULL;
        line = (p != NULL) ? strtol(p + 1, NULL, 10) : -1;
        snprintf(e->status, sizeof e->status, "Kaydedildi, ama sözdizimi hatası: %s",
                 msg != NULL ? msg : "?");
        e->status_err = true;
        if (line <= 0) {
            line = -1;
        }
    }
    lua_close(L);
    return line;
}

/**
 * @brief Script'i kaydeder ve sözdizimini kontrol eder.
 * @return Kayıt başarılıysa true
 */
static bool save(editor_t *e)
{
    int32_t out_id = 0;
    app_err_t err;
    long bad_line;

    if ((console_perms() & PERM_SCRIPT_EDIT) == 0U) {
        set_status(e, true, "Kaydetme yetkiniz yok (script_edit)");
        return false;
    }
    err = script_store_save(e->is_new ? -1 : e->meta.id, e->meta.name, e->meta.desc, e->buf, e->len,
                            e->meta.autorun, &out_id);
    if (!app_ok(err)) {
        set_status(e, true, err.msg);
        return false;
    }
    e->meta.id = out_id;
    e->is_new = false;
    e->modified = false;
    bad_line = syntax_check(e);
    if (bad_line == 0) {
        snprintf(e->status, sizeof e->status, "Kaydedildi (%u bayt), sözdizimi tamam", (unsigned)e->len);
        e->status_err = false;
    } else if (bad_line > 0) {
        e->cur = line_offset(e, (size_t)bad_line - 1U);     /* hatalı satıra git */
        e->want_col = 0;
    }
    return true;
}

/** @brief Kaydeder ve script'i canlı çıktıyla çalıştırır; sonra editöre döner. */
static void save_and_run(editor_t *e)
{
    char cmd[48];

    if (!save(e)) {
        return;
    }
    if (e->status_err) {
        return;                             /* sözdizimi hatası: çalıştırma */
    }
    if ((console_perms() & PERM_SCRIPT_RUN) == 0U) {
        set_status(e, true, "Çalıştırma yetkiniz yok (script_run)");
        return;
    }
    snprintf(cmd, sizeof cmd, "script run %ld", (long)e->meta.id);
    ui_text_begin("Script çalışıyor — Ctrl+C: durdur, q: izlemeyi bırak");
    console_exec(cmd);
    ui_text_end();
    ui_clear();
    set_status(e, false, "Editöre dönüldü");
}

/** @brief Ctrl+G: satıra git. */
static void goto_line(editor_t *e)
{
    char buf[8] = "";

    if (ui_input("Satıra git", "Satır numarası:", buf, sizeof buf, false)) {
        const long n = strtol(buf, NULL, 10);
        if (n > 0) {
            e->cur = line_offset(e, (size_t)n - 1U);
            e->want_col = 0;
        }
    }
    ui_clear();
}

/* ======================================================================== */
/*  Çizim                                                                     */
/* ======================================================================== */

/** @brief Ekranı (yalnızca değişen satırları) çizer ve imleci yerleştirir. */
static void render(editor_t *e)
{
    const size_t cur_line = line_of(e, e->cur);
    const size_t cur_col = col_of(e, e->cur);
    const size_t total = line_count(e);
    char row[640], fit[640], text[400], title[160];
    size_t off;

    /* Kaydırma */
    if (cur_line < e->top) {
        e->top = cur_line;
    } else if (cur_line >= e->top + ED_LINES) {
        e->top = cur_line - ED_LINES + 1U;
    }
    if (cur_col < e->hscroll) {
        e->hscroll = cur_col;
    } else if (cur_col >= e->hscroll + ED_TEXT_W - 1U) {
        e->hscroll = cur_col - ED_TEXT_W + 2U;
    }

    snprintf(title, sizeof title, " Editör: %s%s   Satır %u/%u  Sütun %u   %u/%u B",
             e->meta.name, e->modified ? " *" : "", (unsigned)cur_line + 1U, (unsigned)total,
             (unsigned)cur_col + 1U, (unsigned)e->len, (unsigned)SCRIPT_SRC_MAX);
    snprintf(row, sizeof row, UI_TITLE "%s", ui_fit(fit, sizeof fit, title, UI_W));
    ui_row(1, row);

    off = line_offset(e, e->top);
    for (unsigned i = 0; i < ED_LINES; i++) {
        const size_t ln = e->top + i;
        if (ln >= total) {
            snprintf(row, sizeof row, UI_DIM "   ~ " UI_BASE "%s", ui_fit(fit, sizeof fit, "", ED_TEXT_W));
            ui_row(ED_TOP + i, row);
            continue;
        }
        /* Satırın hscroll'dan itibaren görünen kısmı (TAB ve kontrol karakterleri tek boşluk) */
        size_t o = 0;
        size_t p = off_at_col(e, off, e->hscroll);
        const size_t le = line_end(e, off);
        while (p < le && o + 1U < sizeof text) {
            const char c = e->buf[p++];
            text[o++] = ((unsigned char)c < 0x20U) ? ' ' : c;
        }
        text[o] = '\0';
        snprintf(row, sizeof row, "%s%4u " UI_BASE "%s", ln == cur_line ? UI_VALUE : UI_DIM,
                 (unsigned)ln + 1U, ui_fit(fit, sizeof fit, text, ED_TEXT_W));
        ui_row(ED_TOP + i, row);
        off = (le < e->len) ? le + 1U : e->len;
    }

    if (e->status[0] != '\0') {
        snprintf(title, sizeof title, " %s", e->status);
        snprintf(row, sizeof row, "%s%s", e->status_err ? UI_ERR : UI_OK, ui_fit(fit, sizeof fit, title, UI_W));
    } else {
        snprintf(row, sizeof row, UI_TITLE "%s",
                 ui_fit(fit, sizeof fit, " ^S Kaydet  ^R Kaydet+Çalıştır  ^K Satır sil  ^G Satıra git  "
                        "Esc Çık", UI_W));
    }
    ui_row(UI_ROWS, row);

    ui_goto(ED_TOP + (unsigned)(cur_line - e->top), ED_GUTTER + 1U + (unsigned)(cur_col - e->hscroll));
    ui_cursor(true);
}

/* ======================================================================== */
/*  Ana döngü                                                                 */
/* ======================================================================== */

/**
 * @brief Tek tuşu işler.
 * @return Editörden çıkılacaksa true
 */
static bool handle_key(editor_t *e, int k)
{
    bool vertical = false;

    switch (k) {
    case KEY_LEFT:  e->cur = prev_char(e, e->cur); break;
    case KEY_RIGHT: e->cur = next_char(e, e->cur); break;
    case KEY_UP:    move_vert(e, -1); vertical = true; break;
    case KEY_DOWN:  move_vert(e, 1); vertical = true; break;
    case KEY_PGUP:  move_vert(e, -(long)ED_PAGE); vertical = true; break;
    case KEY_PGDN:  move_vert(e, (long)ED_PAGE); vertical = true; break;
    case KEY_HOME:  e->cur = line_start(e, e->cur); break;
    case KEY_END:   e->cur = line_end(e, e->cur); break;
    case KEY_ENTER: newline(e); break;
    case KEY_TAB:   (void)insert(e, ED_TAB, sizeof ED_TAB - 1U); break;
    case KEY_BS:    erase(e, prev_char(e, e->cur), e->cur); break;
    case KEY_DEL:   erase(e, e->cur, next_char(e, e->cur)); break;
    case KEY_CTRL('k'): delete_line(e); break;
    case KEY_CTRL('s'): case KEY_CTRL('o'): (void)save(e); return false;
    case KEY_CTRL('r'): case KEY_F5: save_and_run(e); return false;
    case KEY_CTRL('g'): goto_line(e); break;
    case KEY_CTRL('l'): ui_clear(); break;
    case KEY_ESC: case KEY_CTRL('x'):
        if (!e->modified) {
            return true;
        }
        if (ui_confirm("Çıkış", "Kaydedilmemiş değişiklikler var. Kaydedip çıkılsın mı?")) {
            return save(e);                 /* kayıt başarısızsa editörde kalınır */
        }
        if (ui_confirm("Çıkış", "Değişiklikler atılsın ve çıkılsın mı?")) {
            return true;
        }
        return false;                       /* diyalog önbelleği geçersiz kıldı: ekran yeniden çizilir */
    default:
        if (k >= 0x20 && k <= 0xFF && k != 0x7F) {
            const char c = (char)k;
            (void)insert(e, &c, 1);
        } else {
            return false;
        }
        break;
    }
    e->status[0] = '\0';
    if (!vertical) {
        e->want_col = col_of(e, e->cur);
    }
    return false;
}

/** @brief Script kaynağını buffer'a yükler. */
static void load(editor_t *e)
{
    int n;

    while (e->len < e->meta.src_size &&
           (n = script_store_read_src(e->meta.id, e->len, e->buf + e->len, e->meta.src_size - e->len)) > 0) {
        e->len += (size_t)n;
    }
}

/** @brief Editörü açar. */
void editor_run(const script_meta_t *meta, bool is_new)
{
    editor_t *e = pvPortMalloc(sizeof *e);

    if (e == NULL || (e->buf = pvPortMalloc(SCRIPT_SRC_MAX + 1U)) == NULL) {
        vPortFree(e);
        ui_msg("Editör", "Bellek yetersiz");
        return;
    }
    e->len = 0;
    e->cur = 0;
    e->top = 0;
    e->hscroll = 0;
    e->want_col = 0;
    e->modified = false;
    e->is_new = is_new;
    e->fed = false;
    e->meta = *meta;
    e->status_err = false;
    if (!is_new) {
        load(e);
        set_status(e, false, "^S Kaydet  ^R Kaydet+Çalıştır  ^K Satır sil  ^G Satıra git  Esc Çık");
    } else {
        set_status(e, false, "Yeni script. Kodu yazın veya yapıştırın; ^S ile kaydedin.");
    }

    ui_clear();
    for (;;) {
        bool quit;
        int k;

        render(e);
        k = ui_key(ED_IDLE_MS);
        if (k == KEY_NONE) {
            break;                          /* uzun süre işlem yok */
        }
        quit = handle_key(e, k);
        while (!quit && log_rx_pending()) { /* yapıştırma: hepsini işle, bir kez çiz */
            k = ui_key(0);
            if (k != KEY_NONE) {
                quit = handle_key(e, k);
            }
        }
        if (quit) {
            break;
        }
    }
    ui_cursor(false);
    vPortFree(e->buf);
    vPortFree(e);
}
