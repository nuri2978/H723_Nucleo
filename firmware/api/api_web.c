/**
 * @file    api_web.c
 * @brief   GET / : gzip'li index.html (ETag ile 304 desteği).
 */
#include <string.h>

#include "api/api.h"
#include "web_index.h"

/**
 * @brief Gömülü arayüzü gönderir; If-None-Match eşleşirse 304 döner.
 */
void api_web_index(http_request_t *req, http_response_t *res)
{
    static const char hdrs[] =
        "Content-Encoding: gzip\r\n"
        "Cache-Control: no-cache\r\n"
        "ETag: " WEB_INDEX_ETAG "\r\n";

    if (strcmp(req->if_none_match, WEB_INDEX_ETAG) == 0) {
        http_begin(res, 304, NULL, "ETag: " WEB_INDEX_ETAG "\r\n", -1);
        return;
    }
    http_begin(res, 200, "text/html; charset=utf-8", hdrs, (int32_t)WEB_INDEX_HTML_GZ_LEN);
    http_write(res, web_index_html_gz, WEB_INDEX_HTML_GZ_LEN);
}
