/**
 * @file    app_err.h
 * @brief   Modüller arası hata dönüşü: HTTP durum kodu + Türkçe mesaj.
 *
 * Aynı hata hem web API'sinde (toast) hem UART terminalinde gösterilir.
 */
#ifndef APP_ERR_H
#define APP_ERR_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint16_t    status;     /* 0 = başarılı, aksi halde HTTP durum kodu */
    const char *msg;
} app_err_t;

#define APP_OK                 ((app_err_t){ 0, NULL })
#define APP_ERR(code, text)    ((app_err_t){ (code), (text) })

/** @brief Hata yoksa true. */
static inline bool app_ok(app_err_t e)
{
    return e.status == 0U;
}

#endif /* APP_ERR_H */
