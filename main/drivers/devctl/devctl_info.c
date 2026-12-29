// The figures the remote control reads out: each app's pool and stack
// for GET /app/list, and the machine's memory, storage, versions
// and tables for GET /sys/info (doc/device_info/plan.md).
//
// The same numbers the serial dumps print every ten seconds (the VM pool
// table of fmrb_app_pool.c, fmrb_task's stack column, "IRAM free:" and the
// "M1|" lines), so a tool can read them over WiFi instead of holding a serial
// capture open. Nothing is kept for them: each answer is worked out when it
// is asked for, into the caller's buffer, from state the system keeps anyway
// -- no task, timer, sampling or counter runs for them in between (so there is
// no CPU load figure, and no app running time: both would need bookkeeping).
//
// An ESP32 driver like the server it answers on (devctl_http.c), so it reads
// the heap and the WiFi signal through IDF directly.

#include "devctl_info.h"
#include "devctl_http.h"
#include "ble_task.h"

#include "fmrb.h"
#include "fmrb_app.h"
#include "fmrb_attr.h"
#include "fmrb_hal_file.h"
#include "fmrb_hal_time.h"
#include "fmrb_limits.h"
#include "fmrb_link_version.h"
#include "fmrb_rtos.h"
#include "fmrb_kernel.h"
#include "wifi_task.h"
#ifdef FMRB_C6_UPDATER
#include "c6_update.h"
#else
#define c6_update_is_busy() false
#endif
#if defined(FMRB_HAS_LOCAL_DISPLAY)
#include "display_local_task.h"
#include "fmrb_present_pace.h"
#endif

#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_wifi.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// /sys/info's task list; the HTTP server's one task is the only user.
FMRB_EXT_RAM_BSS_ATTR static fmrb_task_info_t s_tasks[FMRB_TASK_MONITOR_MAX];

// An appender that never runs past cap: once the document is full, the rest
// is dropped and the caller gets what fitted (always terminated).
typedef struct {
    char *buf;
    size_t cap;
    size_t off;
} info_out_t;

static void out_add(info_out_t *o, const char *fmt, ...)
{
    if (o->off + 1 >= o->cap) return;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(o->buf + o->off, o->cap - o->off, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    o->off += (size_t)n;
    if (o->off >= o->cap) o->off = o->cap - 1;
}

// A JSON string: the name of an app is the user's text.
static void out_str(info_out_t *o, const char *s)
{
    out_add(o, "\"");
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (*p == '"' || *p == '\\' || *p < 0x20) {
            out_add(o, *p < 0x20 ? "\\u%04x" : "\\%c", *p);
        } else if (o->off + 1 < o->cap) {
            o->buf[o->off++] = (char)*p;
            o->buf[o->off] = '\0';
        }
    }
    out_add(o, "\"");
}

static const char *info_state_name(fmrb_proc_state_t s)
{
    switch (s) {
    case PROC_STATE_FREE:      return "FREE";
    case PROC_STATE_INIT:      return "INIT";
    case PROC_STATE_RUNNING:   return "RUNNING";
    case PROC_STATE_SUSPENDED: return "SUSPENDED";
    case PROC_STATE_STOPPING:  return "STOPPING";
    default:                   return "UNKNOWN";
    }
}

size_t devctl_info_apps_json(char *buf, size_t cap)
{
    if (!buf || cap == 0) return 0;
    int64_t t0 = (int64_t)fmrb_hal_time_get_us();
    info_out_t o = { buf, cap, 0 };
    buf[0] = '\0';

    fmrb_app_info_t list[FMRB_MAX_APPS];
    int32_t n = fmrb_app_ps(list, FMRB_MAX_APPS);
    if (n < 0) n = 0;

    out_add(&o, "{\"apps\":[");
    for (int32_t i = 0; i < n; i++) {
        fmrb_app_usage_t u;
        if (!fmrb_app_usage(list[i].app_id, list[i].gen, &u)) {
            memset(&u, 0, sizeof(u));
        }
        out_add(&o, "%s{\"pid\":%d,\"name\":", i ? "," : "", (int)list[i].app_id);
        out_str(&o, list[i].app_name);
        out_add(&o, ",\"state\":\"%s\",\"engine\":\"%s\"", info_state_name(list[i].state),
                fmrb_vm_type_name(list[i].vm_type));
        out_add(&o, ",\"mem_total\":%u,\"mem_used\":%u,\"mem_peak\":%u,\"mem_largest\":%u,\"mem_frag\":%d",
                (unsigned)list[i].mem_total, (unsigned)list[i].mem_used, (unsigned)u.mem_peak,
                (unsigned)u.mem_largest, (int)list[i].mem_frag);
        // The lowest the task's stack has had free since it started, in
        // bytes: the Free column of the serial task table.
        out_add(&o, ",\"stack_free\":%u,\"exc_hw\":%d,\"catch_hw\":%d,\"extra_canvases\":%u}",
                (unsigned)(list[i].stack_high_water * sizeof(StackType_t)),
                (int)list[i].exc_hw, (int)list[i].catch_hw,
                (unsigned)u.extra_canvases);
    }
    out_add(&o, "],\"took_us\":%u}", (unsigned)((int64_t)fmrb_hal_time_get_us() - t0));
    return o.off;
}

static void out_heap(info_out_t *o, const char *name, uint32_t caps)
{
    out_add(o, ",\"%s\":{\"free\":%u,\"min_free\":%u,\"largest\":%u,\"total\":%u}", name,
            (unsigned)heap_caps_get_free_size(caps),
            (unsigned)heap_caps_get_minimum_free_size(caps),
            (unsigned)heap_caps_get_largest_free_block(caps),
            (unsigned)heap_caps_get_total_size(caps));
}

// One filesystem's size, or nothing when it is not there (no card).
static void out_fs(info_out_t *o, const char *name, const char *path)
{
    uint64_t total = 0, free_bytes = 0;
    if (fmrb_hal_file_statfs(path, &total, &free_bytes) != FMRB_OK) return;
    out_add(o, ",\"%s\":{\"total\":%llu,\"free\":%llu}", name,
            (unsigned long long)total, (unsigned long long)free_bytes);
}

size_t devctl_info_sys_json(char *buf, size_t cap, bool with_fs)
{
    if (!buf || cap == 0) return 0;
    int64_t t0 = (int64_t)fmrb_hal_time_get_us();
    info_out_t o = { buf, cap, 0 };
    buf[0] = '\0';

    const esp_app_desc_t *app = esp_app_get_description();
    out_add(&o, "{\"ok\":true,\"os\":\"%s\",\"build\":\"%.31s\",\"link\":%d,\"board\":\"%s\",\"chip\":\"%s\"",
            FMRB_OS_VERSION, app->version, FMRB_LINK_VERSION, devctl_board_name(),
            CONFIG_IDF_TARGET);
    out_add(&o, ",\"uptime_ms\":%llu", (unsigned long long)fmrb_hal_time_get_ms());

    out_heap(&o, "internal", MALLOC_CAP_INTERNAL);
    out_heap(&o, "psram", MALLOC_CAP_SPIRAM);

    // The user apps running against the slots system_conf.toml's max_apps
    // admits (the system's own four are not counted on either side).
    fmrb_app_info_t list[FMRB_MAX_APPS];
    int32_t n = fmrb_app_ps(list, FMRB_MAX_APPS);
    int running = 0;
    for (int32_t i = 0; i < n; i++) {
        if (list[i].app_id >= PROC_ID_USER_APP0) running++;
    }
    const fmrb_system_config_t *conf = fmrb_kernel_get_config();
    int max_apps = conf ? (int)conf->max_apps : FMRB_MAX_APPS;
    out_add(&o, ",\"apps\":{\"running\":%d,\"max\":%d}", running, max_apps - FMRB_SYSTEM_PROC_COUNT);

#if defined(FMRB_HAS_LOCAL_DISPLAY)
    display_local_usage_t g;
    display_local_usage(&g);
    out_add(&o, ",\"gfx\":{\"canvases\":[%u,%u],\"images\":[%u,%u],"
                "\"sprite_images\":[%u,%u],\"sprite_instances\":[%u,%u]}",
            g.canvases, g.canvases_max, g.images, g.images_max,
            g.sprite_images, g.sprite_images_max, g.sprite_instances, g.sprite_instances_max);
    // How often and for how many ms presents slept, and how often one gave up.
    uint32_t waits, wait_ms, gave_up;
    fmrb_present_pace_stats(&waits, &wait_ms, &gave_up);
    out_add(&o, ",\"present_waits\":[%u,%u,%u]", (unsigned)waits, (unsigned)wait_ms, (unsigned)gave_up);
    display_local_stats_t st;
    display_local_stats(&st);
    if (st.closed_ms) {
        out_add(&o, ",\"frames\":{\"age_ms\":%u,\"n\":%u,\"render_ms\":[%u,%u],\"frame_us\":[%u,%u],"
                    "\"shown_us\":[%u,%u,%u]}",
                (unsigned)((uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS) - st.closed_ms),
                (unsigned)st.frames, (unsigned)st.render_avg_ms, (unsigned)st.render_max_ms,
                (unsigned)st.frame_avg_us, (unsigned)st.frame_max_us, (unsigned)st.shown_median_us,
                (unsigned)st.shown_p95_us, (unsigned)st.shown_max_us);
    }
#endif

    // [name, stack size, lowest free so far]: the serial task table.
    int tn = fmrb_task_get_status_list(s_tasks, FMRB_TASK_MONITOR_MAX);
    out_add(&o, ",\"tasks\":[");
    bool first = true;
    for (int i = 0; i < tn; i++) {
        if (!s_tasks[i].active) continue;
        out_add(&o, first ? "[" : ",[");
        out_str(&o, s_tasks[i].name);
        out_add(&o, ",%u,%u]", (unsigned)s_tasks[i].stack_size, (unsigned)s_tasks[i].stack_free);
        first = false;
    }
    out_add(&o, "]");

    // The signal only; the record also names the network, which stays here.
    // Left out while BLE is being switched: this is an RPC to the C6, and one
    // beside the switch's takes the other's answer (ble_task.c c6_bt_off). The
    // same while the C6's firmware is being rewritten.
    if (wifi_is_connected() && !ble_service_is_switching() && !c6_update_is_busy()) {
        wifi_ap_record_t ap;
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
            out_add(&o, ",\"wifi\":{\"rssi\":%d}", (int)ap.rssi);
        }
    }

    if (with_fs) {
        int64_t f0 = (int64_t)fmrb_hal_time_get_us();
        // "/" and "/home" are the same partition (storage); the card when
        // one is in.
        out_fs(&o, "storage", "/");
        out_fs(&o, "sd", "/mnt/sd");
        out_add(&o, ",\"fs_took_us\":%u", (unsigned)((int64_t)fmrb_hal_time_get_us() - f0));
    }
    out_add(&o, ",\"took_us\":%u}", (unsigned)((int64_t)fmrb_hal_time_get_us() - t0));
    return o.off;
}
