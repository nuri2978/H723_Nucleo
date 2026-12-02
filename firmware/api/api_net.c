/**
 * @file    api_net.c
 * @brief   GET/PUT /api/net (yetki: net).
 */
#include <string.h>

#include "api/api.h"
#include "api/api_util.h"
#include "net/net_manager.h"
#include "util/fmt.h"
#include "util/net_validate.h"

/** @brief Adresi "a.b.c.d" (0 ise "") olarak yazar. */
static void kv_ip(json_writer_t *w, const char *k, uint32_t ip)
{
    char s[16] = "";

    if (ip != 0U) {
        fmt_ip(ip, s, sizeof s);
    }
    jw_kv_str(w, k, s);
}

/** @brief Bağlantı hızı metni. */
static const char *speed_str(const eth_link_t *l)
{
    if (!l->up) {
        return "";
    }
    if (l->speed_mbps == 100U) {
        return l->full_duplex ? "100M Full" : "100M Half";
    }
    return l->full_duplex ? "10M Full" : "10M Half";
}

/**
 * @brief GET /api/net -> {config:{...}, active:{...}}
 */
void api_net_get(http_request_t *req, http_response_t *res)
{
    net_config_t cfg;
    net_status_t st;
    json_writer_t w;
    char mac[18];

    (void)req;
    net_get_config(&cfg);
    net_get_status(&st);
    fmt_mac(st.mac, mac, sizeof mac);

    http_json_begin(res, &w, 200);
    jw_obj_begin(&w);

    jw_key(&w, "config");
    jw_obj_begin(&w);
    jw_kv_str(&w, "mode", cfg.mode == NET_MODE_DHCP ? "dhcp" : "static");
    kv_ip(&w, "ip", cfg.ip);
    kv_ip(&w, "mask", cfg.mask);
    kv_ip(&w, "gw", cfg.gw);
    kv_ip(&w, "dns", cfg.dns);
    jw_kv_str(&w, "host", cfg.host);
    jw_obj_end(&w);

    jw_key(&w, "active");
    jw_obj_begin(&w);
    jw_kv_str(&w, "mode", st.mode == NET_MODE_DHCP ? "dhcp" : "static");
    jw_kv_bool(&w, "link", st.link.up);
    jw_kv_str(&w, "speed", speed_str(&st.link));
    jw_kv_str(&w, "mac", mac);
    kv_ip(&w, "ip", st.ip);
    kv_ip(&w, "mask", st.mask);
    kv_ip(&w, "gw", st.gw);
    kv_ip(&w, "dns", st.dns);
    jw_key(&w, "lease");
    if (st.has_lease) {
        char server[16];
        fmt_ip(st.lease_server, server, sizeof server);
        jw_obj_begin(&w);
        jw_kv_str(&w, "server", server);
        jw_kv_int(&w, "left", st.lease_left_s);
        jw_obj_end(&w);
    } else {
        jw_null(&w);
    }
    jw_obj_end(&w);

    jw_obj_end(&w);
}

/**
 * @brief İsteğe bağlı adres alanını okur. Alan yoksa/boşsa 0.
 * @return Biçim hatalıysa false
 */
static bool read_ip(json_doc_t *d, const char *key, uint32_t *ip)
{
    char s[20];

    *ip = 0;
    if (json_obj_get(d, 0, key) < 0) {
        return true;
    }
    if (!json_get_str(d, 0, key, s, sizeof s)) {
        return false;
    }
    return s[0] == '\0' || fmt_parse_ip(s, ip) != 0;
}

/**
 * @brief PUT /api/net {mode,ip,mask,gw,dns,host,rollback}
 *        Yanıt hemen döner; ayar ~500 ms sonra uygulanır.
 *        DHCP modunda statik alanlar yedek adrestir; geçersizse mevcut yedek korunur.
 */
void api_net_put(http_request_t *req, http_response_t *res)
{
    json_doc_t doc;
    net_config_t cfg, cur;
    char mode[8];
    bool rollback = true;
    uint32_t ip, mask, gw, dns;
    bool ok;

    if (!api_parse_json(req, res, &doc)) {
        return;
    }
    net_get_config(&cur);
    cfg = cur;
    if (!json_get_str(&doc, 0, "mode", mode, sizeof mode) ||
        (strcmp(mode, "dhcp") != 0 && strcmp(mode, "static") != 0)) {
        http_send_error(res, 400, "Geçersiz mod");
        return;
    }
    cfg.mode = (strcmp(mode, "dhcp") == 0) ? NET_MODE_DHCP : NET_MODE_STATIC;
    (void)json_get_bool(&doc, 0, "rollback", &rollback);
    if (json_obj_get(&doc, 0, "host") >= 0 &&
        !json_get_str(&doc, 0, "host", cfg.host, sizeof cfg.host)) {
        http_send_error(res, 400, "Geçersiz hostname (harf, rakam, -; en fazla 31)");
        return;
    }
    if (cfg.host[0] == '\0') {
        strcpy(cfg.host, cur.host);
    }

    ok = read_ip(&doc, "ip", &ip) && read_ip(&doc, "mask", &mask);
    if (cfg.mode == NET_MODE_STATIC) {
        if (!ok || ip == 0U) {
            http_send_error(res, 400, "Geçersiz IP adresi");
            return;
        }
        if (!net_mask_valid(mask)) {
            http_send_error(res, 400, "Geçersiz alt ağ maskesi");
            return;
        }
        if (!read_ip(&doc, "gw", &gw)) {
            http_send_error(res, 400, "Geçersiz ağ geçidi");
            return;
        }
        if (!read_ip(&doc, "dns", &dns)) {
            http_send_error(res, 400, "Geçersiz DNS");
            return;
        }
        cfg.ip = ip; cfg.mask = mask; cfg.gw = gw; cfg.dns = dns;
    } else if (ok && ip != 0U && read_ip(&doc, "gw", &gw) && read_ip(&doc, "dns", &dns) &&
               app_ok(net_validate_static(ip, mask, gw))) {
        cfg.ip = ip; cfg.mask = mask; cfg.gw = gw; cfg.dns = dns;   /* yeni yedek adres */
    }

    api_send_err(res, net_request_apply(&cfg, rollback));
}
