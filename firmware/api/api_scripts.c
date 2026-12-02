/**
 * @file    api_scripts.c
 * @brief   Script uçları: liste, detay, kaydet, modül yükle, sil, çalıştır, durdur, durum.
 */
#include <stdlib.h>
#include <string.h>

#include "api/api.h"
#include "api/api_util.h"
#include "script/script_host.h"
#include "script/script_log.h"
#include "script/script_store.h"
#include "sys/clock.h"

#define SRC_CHUNK 256U

/**
 * @brief URL'deki id parametresini sayıya çevirir.
 * @return Geçerliyse true
 */
static bool param_id(const http_request_t *req, int32_t *id)
{
    char *end;
    long v = strtol(req->param, &end, 10);

    if (*end != '\0' || v <= 0 || v > 1000000) {
        return false;
    }
    *id = (int32_t)v;
    return true;
}

/** @brief Ortak script alanlarını yazar (src hariç). */
static void write_meta_fields(json_writer_t *w, const script_meta_t *m)
{
    char updated[20];

    clock_format(m->updated, updated, sizeof updated);
    jw_kv_int(w, "id", m->id);
    jw_kv_str(w, "name", m->name);
    jw_kv_str(w, "desc", m->desc);
    jw_kv_bool(w, "autorun", m->autorun);
    jw_key(w, "bin");
    if (m->bin_type == SCRIPT_BIN_NONE) {
        jw_null(w);
    } else {
        jw_obj_begin(w);
        jw_kv_str(w, "type", script_bin_name(m->bin_type));
        jw_kv_int(w, "size", m->bin_size);
        jw_obj_end(w);
    }
    jw_kv_str(w, "updated", updated);
}

/** @brief Çalışan script'in id'sini ya da null yazar. */
static void write_running(json_writer_t *w, const char *key)
{
    script_status_t st;

    script_engine_status(&st);
    jw_key(w, key);
    if (st.running) {
        jw_int(w, st.id);
    } else {
        jw_null(w);
    }
}

/** @brief Liste callback'i: her script'i JSON nesnesi olarak yazar. */
static bool list_cb(const script_meta_t *m, void *ctx)
{
    json_writer_t *w = ctx;

    jw_obj_begin(w);
    write_meta_fields(w, m);
    jw_obj_end(w);
    return true;
}

/**
 * @brief GET /api/scripts
 */
void api_scripts_list(http_request_t *req, http_response_t *res)
{
    json_writer_t w;

    (void)req;
    http_json_begin(res, &w, 200);
    jw_obj_begin(&w);
    jw_key(&w, "scripts");
    jw_arr_begin(&w);
    script_store_foreach(list_cb, &w);
    jw_arr_end(&w);
    write_running(&w, "running");
    jw_obj_end(&w);
}

/**
 * @brief GET /api/scripts/{id}: meta + src (flash'tan parça parça akıtılır).
 */
void api_scripts_get(http_request_t *req, http_response_t *res)
{
    script_meta_t m;
    json_writer_t w;
    char chunk[SRC_CHUNK];
    size_t off = 0;
    int32_t id;
    int n;

    if (!param_id(req, &id) || !script_store_get(id, &m)) {
        http_send_error(res, 404, "Bulunamadı");
        return;
    }
    http_json_begin(res, &w, 200);
    jw_obj_begin(&w);
    write_meta_fields(&w, &m);
    jw_key(&w, "src");
    jw_str_begin(&w);
    while ((n = script_store_read_src(id, off, chunk, sizeof chunk)) > 0) {
        jw_str_chunk(&w, chunk, (size_t)n);
        off += (size_t)n;
    }
    jw_str_end(&w);
    jw_obj_end(&w);
}

/**
 * @brief POST /api/scripts {id|null,name,desc,src,autorun} -> {id}
 */
void api_scripts_save(http_request_t *req, http_response_t *res)
{
    json_doc_t doc;
    char name[SCRIPT_NAME_MAX + 2], desc[SCRIPT_DESC_BYTES + 2];
    char *src = (char *)"";
    size_t src_len = 0;
    int32_t id = -1, out_id = 0;
    bool autorun = false;
    json_writer_t w;
    app_err_t err;

    if (!api_parse_json(req, res, &doc)) {
        return;
    }
    if (!json_is_null(&doc, 0, "id") && json_obj_get(&doc, 0, "id") >= 0 &&
        !json_get_int(&doc, 0, "id", &id)) {
        http_send_error(res, 400, "Geçersiz id");
        return;
    }
    if (!json_get_str(&doc, 0, "name", name, sizeof name)) {
        http_send_error(res, 400, "Geçersiz ad (harf, rakam, _ -; en fazla 24)");
        return;
    }
    if (json_obj_get(&doc, 0, "desc") < 0) {
        desc[0] = '\0';
    } else if (!json_get_str(&doc, 0, "desc", desc, sizeof desc)) {
        http_send_error(res, 400, "Açıklama en fazla 80 karakter");
        return;
    }
    (void)json_get_bool(&doc, 0, "autorun", &autorun);
    const int src_tok = json_obj_get(&doc, 0, "src");
    if (src_tok >= 0 && !json_tok_str(&doc, src_tok, &src, &src_len)) {
        http_send_error(res, 400, "Geçersiz kaynak kod");
        return;
    }

    err = script_store_save(id, name, desc, src, src_len, autorun, &out_id);
    if (!app_ok(err)) {
        api_send_err(res, err);
        return;
    }
    http_json_begin(res, &w, 200);
    jw_obj_begin(&w);
    jw_kv_int(&w, "id", out_id);
    jw_obj_end(&w);
}

/**
 * @brief PUT /api/scripts/{id}/bin (application/octet-stream, <= 32 KB)
 */
void api_scripts_put_bin(http_request_t *req, http_response_t *res)
{
    int32_t id;

    if (!param_id(req, &id)) {
        http_send_error(res, 404, "Bulunamadı");
        return;
    }
    if (req->body == NULL || req->body_len == 0U) {
        http_send_error(res, 400, "Boş modül");
        return;
    }
    api_send_err(res, script_store_set_bin(id, req->body, req->body_len));
}

/**
 * @brief DELETE /api/scripts/{id} (çalışan script silinemez)
 */
void api_scripts_delete(http_request_t *req, http_response_t *res)
{
    script_status_t st;
    int32_t id;

    if (!param_id(req, &id)) {
        http_send_error(res, 404, "Bulunamadı");
        return;
    }
    script_engine_status(&st);
    if (st.running && st.id == id) {
        http_send_error(res, 409, "Çalışan script silinemez");
        return;
    }
    api_send_err(res, script_store_delete(id));
}

/**
 * @brief POST /api/script/run {id}
 */
void api_script_run(http_request_t *req, http_response_t *res)
{
    json_doc_t doc;
    int32_t id;

    if (!api_parse_json(req, res, &doc)) {
        return;
    }
    if (!json_get_int(&doc, 0, "id", &id)) {
        http_send_error(res, 400, "Geçersiz id");
        return;
    }
    api_send_err(res, script_engine_run(id));
}

/**
 * @brief POST /api/script/stop
 */
void api_script_stop(http_request_t *req, http_response_t *res)
{
    (void)req;
    script_engine_stop();
    http_send_ok(res);
}

/**
 * @brief GET /api/script/status?since=N -> {running,t,log:[{seq,t,c}]}
 */
void api_script_status(http_request_t *req, http_response_t *res)
{
    script_status_t st;
    script_log_line_t line;
    json_writer_t w;
    int32_t since_arg = http_query_int(req, "since", 0);
    uint32_t since = since_arg > 0 ? (uint32_t)since_arg : 0U;

    script_engine_status(&st);
    http_json_begin(res, &w, 200);
    jw_obj_begin(&w);
    jw_key(&w, "running");
    if (st.running) {
        jw_int(&w, st.id);
    } else {
        jw_null(&w);
    }
    jw_kv_int(&w, "t", st.elapsed_s);
    jw_key(&w, "log");
    jw_arr_begin(&w);
    for (unsigned n = 0; n < SCRIPT_LOG_LINES && script_log_next(&since, &line); n++) {
        jw_obj_begin(&w);
        jw_kv_int(&w, "seq", line.seq);
        jw_kv_str(&w, "t", line.text);
        jw_kv_str(&w, "c", script_log_class_str(line.cls));
        jw_obj_end(&w);
    }
    jw_arr_end(&w);
    jw_obj_end(&w);
}
