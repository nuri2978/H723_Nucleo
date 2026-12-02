/**
 * @file    console_ui.h
 * @brief   ANSI terminal ekran katmanı: tuş okuma, satır önbellekli çizim ve
 *          BIOS tarzı diyaloglar (mesaj, onay, metin girişi, seçim listesi).
 *
 * Ekran 80x24 kabul edilir; yalnızca 1..23. satırlar kullanılır (son satıra
 * yazmak bazı terminallerde kaydırmaya yol açar). Türkçe karakterler için
 * terminal UTF-8 olmalıdır.
 */
#ifndef CONSOLE_UI_H
#define CONSOLE_UI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define UI_W        80U
#define UI_ROWS     23U

/* Renkler (ön plan;arka plan). Hepsi önce sıfırlar, böylece birbirine karışmaz. */
#define UI_BASE     "\x1b[0;37;44m"     /* mavi zemin, gri yazı */
#define UI_BRIGHT   "\x1b[0;1;37;44m"
#define UI_VALUE    "\x1b[0;1;33;44m"   /* sarı değer */
#define UI_HEAD     "\x1b[0;1;36;44m"   /* camgöbeği başlık */
#define UI_DIM      "\x1b[0;36;44m"
#define UI_OK       "\x1b[0;1;32;44m"
#define UI_ERR      "\x1b[0;1;31;44m"
#define UI_SEL      "\x1b[0;30;47m"     /* seçili satır: gri zemin, siyah yazı */
#define UI_TITLE    "\x1b[0;30;46m"     /* üst başlık çubuğu */
#define UI_BOX      "\x1b[0;30;47m"     /* diyalog kutusu */
#define UI_BOXT     "\x1b[0;1;31;47m"   /* diyalog başlığı */
#define UI_BOXSEL   "\x1b[0;1;37;44m"   /* diyalogda seçili öğe / giriş alanı */
#define UI_RESET    "\x1b[0m"

/** @brief Özel tuş kodları (normal karakterler 0..255 olarak döner). */
enum {
    KEY_NONE = -1,
    KEY_UP = 0x100, KEY_DOWN, KEY_LEFT, KEY_RIGHT,
    KEY_HOME, KEY_END, KEY_PGUP, KEY_PGDN, KEY_DEL,
    KEY_ENTER, KEY_ESC, KEY_BS, KEY_TAB, KEY_F5
};

#define KEY_CTRL(c) ((c) & 0x1F)

/**
 * @brief Bir tuş okur; ok/Home/End/Del/F5 ESC dizilerini çözer.
 * @return Karakter (0..255), KEY_xxx ya da zaman aşımında KEY_NONE
 */
int ui_key(uint32_t timeout_ms);

/** @brief Ham metin yazar. */
void ui_out(const char *s);

/** @brief Biçimli ham metin yazar (en fazla 512 bayt). */
void ui_outf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/** @brief İmleci satır/sütuna (1'den başlar) götürür. */
void ui_goto(unsigned row, unsigned col);

/** @brief İmleci gösterir/gizler. */
void ui_cursor(bool show);

/** @brief Metnin ekran genişliği (ANSI kodları ve UTF-8 devam baytları sayılmaz). */
size_t ui_cols(const char *s);

/**
 * @brief Metni width sütuna kırpar ya da boşlukla doldurur (ANSI kodları korunur).
 * @return dst
 */
char *ui_fit(char *dst, size_t cap, const char *src, size_t width);

/**
 * @brief Satırı çizer; önbellekteki içerikle aynıysa hiç göndermez.
 * @param content Tam satır (renk kodlarıyla, 80 sütun)
 */
void ui_row(unsigned row, const char *content);

/** @brief Satır önbelleğini geçersiz kılar (sonraki çizim tüm satırları gönderir). */
void ui_invalidate(void);

/** @brief Ekranı temizler (önbellek de sıfırlanır). */
void ui_clear(void);

/** @brief Mesaj kutusu; bir tuş bekler. */
void ui_msg(const char *title, const char *text);

/** @brief Evet/Hayır kutusu (varsayılan Hayır). */
bool ui_confirm(const char *title, const char *text);

/**
 * @brief Tek satırlık metin girişi. buf başlangıç değerini içerir.
 * @param hidden Şifre girişi ('*' gösterilir)
 * @return Enter ile onaylandıysa true, Esc ile iptal false
 */
bool ui_input(const char *title, const char *prompt, char *buf, size_t cap, bool hidden);

/**
 * @brief Açılır seçim listesi.
 * @return Seçilen indeks; Esc ile -1
 */
int ui_popup(const char *title, const char *const *items, int n, int sel);

/**
 * @brief İşaretlenebilir liste ([x]/[ ]). Enter/Boşluk değiştirir, son öğe "Kaydet".
 * @param[in,out] mask Bit i = items[i] işaretli
 * @return Kaydet seçildiyse true
 */
bool ui_checklist(const char *title, const char *const *items, int n, uint32_t *mask);

/** @brief Menüden düz terminal çıktısına geçer (başlık çubuğu + temiz ekran). */
void ui_text_begin(const char *title);

/** @brief Düz çıktı ekranını bitirir: bir tuş bekler. */
void ui_text_end(void);

#endif /* CONSOLE_UI_H */
