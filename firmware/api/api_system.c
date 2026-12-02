/**
 * @file    api_system.c
 * @brief   GET /api/health ve GET /api/tasks.
 */
#include "api/api.h"

#include "FreeRTOS.h"
#include "task.h"

#include "drivers/reset_cause.h"
#include "net/net_manager.h"
#include "script/script_host.h"
#include "sys/monitor.h"
#include "util/fmt.h"

/**
 * @brief Ethernet bağlantı hızını "100M Full" biçiminde yazar.
 */
static const char *link_speed_str(const eth_link_t *l)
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
 * @brief Script motoru durumunu yazar: {state:"idle"|"running",name,t}.
 */
static void write_script_state(json_writer_t *w)
{
    script_status_t st;

    script_engine_status(&st);
    jw_key(w, "script");
    jw_obj_begin(w);
    jw_kv_str(w, "state", st.running ? "running" : "idle");
    if (st.running) {
        jw_kv_str(w, "name", st.name);
        jw_kv_int(w, "t", st.elapsed_s);
    }
    jw_obj_end(w);
}

/**
 * @brief Sistem sağlığı: çalışma süresi, CPU, sıcaklık, VDDA, heap, ağ, firmware.
 */
void api_health(http_request_t *req, http_response_t *res)
{
    json_writer_t w;
    monitor_sys_t sys;
    net_status_t  net;
    char ip[16], mac[18];

    (void)req;
    monitor_get_sys(&sys);
    net_get_status(&net);
    fmt_ip(net.ip, ip, sizeof ip);
    fmt_mac(net.mac, mac, sizeof mac);

    http_json_begin(res, &w, 200);
    jw_obj_begin(&w);
    jw_kv_int(&w, "uptime", (int64_t)(xTaskGetTickCount() / configTICK_RATE_HZ));
    jw_kv_fixed(&w, "cpu", sys.cpu_x10, 1);
    jw_kv_fixed(&w, "temp", sys.temp_x10, 1);
    jw_kv_fixed(&w, "vdda", sys.vdda_mv, 3);

    jw_key(&w, "heap");
    jw_obj_begin(&w);
    jw_kv_int(&w, "free", (int64_t)xPortGetFreeHeapSize());
    jw_kv_int(&w, "min", (int64_t)xPortGetMinimumEverFreeHeapSize());
    jw_kv_int(&w, "total", (int64_t)configTOTAL_HEAP_SIZE);
    jw_obj_end(&w);

    jw_key(&w, "eth");
    jw_obj_begin(&w);
    jw_kv_bool(&w, "link", net.link.up);
    jw_kv_str(&w, "speed", link_speed_str(&net.link));
    jw_kv_str(&w, "ip", ip);
    jw_kv_str(&w, "mac", mac);
    jw_obj_end(&w);

    jw_key(&w, "fw");
    jw_obj_begin(&w);
    jw_kv_str(&w, "ver", FW_VERSION);
    jw_kv_str(&w, "build", FW_BUILD_DATE);
    jw_obj_end(&w);

    jw_kv_str(&w, "reset", reset_cause_str());
    write_script_state(&w);
    jw_obj_end(&w);
}

/**
 * @brief FreeRTOS task listesi (Monitor task'ının son 1 sn'lik ölçümü).
 */
void api_tasks(http_request_t *req, http_response_t *res)
{
    monitor_task_t tasks[MONITOR_MAX_TASKS];
    json_writer_t w;
    size_t n;

    (void)req;
    n = monitor_get_tasks(tasks, MONITOR_MAX_TASKS);

    http_json_begin(res, &w, 200);
    jw_obj_begin(&w);
    jw_key(&w, "tasks");
    jw_arr_begin(&w);
    for (size_t i = 0; i < n; i++) {
        jw_obj_begin(&w);
        jw_kv_str(&w, "name", tasks[i].name);
        jw_kv_str(&w, "state", tasks[i].state);
        jw_kv_int(&w, "prio", tasks[i].prio);
        jw_kv_int(&w, "stack", tasks[i].stack_free);
        jw_kv_fixed(&w, "cpu", tasks[i].cpu_x10, 1);
        jw_obj_end(&w);
    }
    jw_arr_end(&w);
    jw_obj_end(&w);
}
