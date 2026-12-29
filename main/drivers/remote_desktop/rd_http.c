// Remote-desktop HTTP/WebSocket server (Phase 1: MJPEG + input).
//
// - "/"           embedded viewer page (tools/web/remote/)
// - "/stream"     MJPEG via multipart/x-mixed-replace; one client at a
//                 time (a second request gets 503). The URI handler
//                 detaches the request (httpd_req_async_handler_begin)
//                 and a dedicated task runs the capture->encode->send
//                 loop: esp_http_server is single-task, so looping in
//                 the handler would starve the WS input frames and the
//                 queued cursor pushes for as long as a client streams.
// - "/ws"         WebSocket: binary input messages (rd_input) from the
//                 browser; JSON cursor/info messages to the browser.
// - "/status"     small JSON status document.
// - "/app/launch" "/app/kill" "/app/list" "/fs/*" "/pair" "/auth"
//                 remote control, registered from drivers/devctl
//                 (doc/dev_remote_ctl/plan.md).
//
// A release build (FMRB_DEV_REMOTE_CTL off) puts the screen and the input
// behind the same guard as devctl (doc/remote_guard G2): /stream answers 401
// and /ws, /ws_video close at once without a paired PC's token (header
// X-Fmrb-Token, or token= in the query as a browser sends it). The viewer's
// page and /status stay open, the page to pair from, /status to find the
// board. Turning the switch off (or revoking the PCs) ends what is open:
// devctl closes the WebSockets, and the MJPEG stream stops at its next frame
// (fmrb_rguard_epoch) and closes its session.
//
// The httpd instance runs on core 0 next to the hosted/lwIP tasks.

#include "rd_http.h"
#include "rd_encoder_jpeg.h"
#include "rd_input.h"
#include "rd_stream.h"
#include "devctl_http.h"

#include "fmrb_app.h"
#include "fmrb_log.h"
#include "fmrb_rtos.h"
#include "display_local_task.h"
#include "host_task.h"
#include "fmrb_kernel.h"
#include "fmrb_attr.h"
#include "wifi_task.h"

#include "esp_http_server.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <string.h>
#include <stdlib.h>
#include <stdatomic.h>
#include "fmrb_task_config.h"
#include "fmrb_hal_file.h"
#include <stdio.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#include <ctype.h>

static const char *TAG = "rd_http";

// Embedded viewer assets (EMBED_FILES in main/CMakeLists.txt)
extern const uint8_t rd_index_html_start[] asm("_binary_index_html_start");
extern const uint8_t rd_index_html_end[]   asm("_binary_index_html_end");
extern const uint8_t rd_remote_js_start[]  asm("_binary_remote_js_start");
extern const uint8_t rd_remote_js_end[]    asm("_binary_remote_js_end");
extern const uint8_t rd_keymap_js_start[]  asm("_binary_keymap_js_start");
extern const uint8_t rd_keymap_js_end[]    asm("_binary_keymap_js_end");

#define RD_WS_MAX_CLIENTS   4
#define RD_CURSOR_PERIOD_MS 100

static httpd_handle_t s_server = NULL;
static rd_http_config_t s_cfg;
static atomic_bool s_stream_busy = false;
static atomic_bool s_stop = false;

// Streaming statistics (updated by the stream loop, read by /status)
static volatile uint32_t s_stat_fps_x10 = 0;
static volatile uint32_t s_stat_kbps = 0;

// WS client registry for async pushes (cursor metadata)
static int s_ws_fds[RD_WS_MAX_CLIENTS];
static portMUX_TYPE s_ws_lock = portMUX_INITIALIZER_UNLOCKED;
static esp_timer_handle_t s_cursor_timer = NULL;
static int s_last_cur_x = -1, s_last_cur_y = -1;
static bool s_last_cur_v = false;
// The screen size last announced with the cursor (0 = none yet). The viewer
// maps its clicks and draws the cursor in this size, so a change is pushed
// even when the cursor itself did not move. PSRAM: internal RAM has no room
// for new statics.
FMRB_EXT_RAM_BSS_ATTR static int s_last_scr_w;
FMRB_EXT_RAM_BSS_ATTR static int s_last_scr_h;

// ---------------------------------------------------------------
// Static assets
// ---------------------------------------------------------------

static esp_err_t asset_handler(httpd_req_t *req)
{
    const uint8_t *start, *end;
    const char *type;
    if (strcmp(req->uri, "/remote.js") == 0) {
        start = rd_remote_js_start; end = rd_remote_js_end;
        type = "application/javascript";
    } else if (strcmp(req->uri, "/keymap.js") == 0) {
        start = rd_keymap_js_start; end = rd_keymap_js_end;
        type = "application/javascript";
    } else {
        start = rd_index_html_start; end = rd_index_html_end;
        type = "text/html";
    }
    httpd_resp_set_type(req, type);
    return httpd_resp_send(req, (const char *)start, end - start);
}

// ---------------------------------------------------------------
// MJPEG stream
// ---------------------------------------------------------------

#define RD_BOUNDARY "fmrbframe"

// Runs on its own task: the request has been detached from the httpd
// task with httpd_req_async_handler_begin() so WS input and cursor
// pushes keep flowing while the stream is live.
static void mjpeg_stream_task(void *arg)
{
    httpd_req_t *req = (httpd_req_t *)arg;

    FMRB_LOGI(TAG, "MJPEG client connected");
    display_local_capture_enable(true);
    display_local_capture_kick();

    httpd_resp_set_type(req,
        "multipart/x-mixed-replace; boundary=" RD_BOUNDARY);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    const uint32_t frame_interval_ms =
        (s_cfg.fps_cap > 0) ? (1000u / s_cfg.fps_cap) : 66u;
    uint32_t last_seq = 0;
    uint32_t frames = 0, bytes = 0;
    int64_t stat_t0 = esp_timer_get_time();
    // Admitted under this epoch: the switch going off or the PCs being
    // revoked moves it, and the stream ends (doc/remote_guard G2).
    const uint32_t epoch = fmrb_rguard_epoch();
    bool guard_ended = false;

    while (!atomic_load(&s_stop)) {
        if (fmrb_rguard_epoch() != epoch || fmrb_rguard_state() == FMRB_RGUARD_CLOSED) {
            FMRB_LOGI(TAG, "MJPEG stream ended: remote control turned off");
            guard_ended = true;
            break;
        }
        int64_t t_frame = esp_timer_get_time();

        // Wait for a newer frame; on timeout resend the latest one as a
        // keepalive (rendering is event-driven and idles when static)
        display_local_capture_frame_t frame;
        fmrb_err_t err = display_local_capture_acquire(last_seq + 1, 500, &frame);
        if (err == FMRB_ERR_TIMEOUT) {
            err = display_local_capture_acquire(0, 100, &frame);
        }
        if (err != FMRB_OK) {
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }
        last_seq = frame.seq;

        // Hold the encoder from the encode until the last byte of it has
        // gone out: the output buffer is the encoder's one and only, and
        // EXPORT_FRAME wants it too.
        const uint8_t *jpeg = NULL;
        size_t jpeg_len = 0;
        if (rd_encoder_jpeg_lock(2000) != FMRB_OK) {
            display_local_capture_release();
            continue;
        }
        // The frame carries its own size: the fullscreen high-resolution
        // mode switches the display between 426x240 and 640x360 while the
        // stream runs, and the encoder follows it frame by frame.
        // This is also where the encoder comes up, for the first client
        // (rd_http_start leaves it down). The quality is passed per frame:
        // the encoder keeps the one its first user asked for, and that may
        // have been EXPORT_FRAME.
        err = rd_encoder_jpeg_init(frame.width, frame.height, s_cfg.jpeg_quality);
        if (err == FMRB_OK) {
            err = rd_encoder_jpeg_encode_q(frame.pixels, s_cfg.jpeg_quality,
                                           &jpeg, &jpeg_len);
        }
        display_local_capture_release();
        if (err != FMRB_OK) {
            rd_encoder_jpeg_unlock();
            break;
        }

        char part_hdr[128];
        int hdr_len = snprintf(part_hdr, sizeof(part_hdr),
                               "--" RD_BOUNDARY "\r\n"
                               "Content-Type: image/jpeg\r\n"
                               "Content-Length: %u\r\n"
                               "X-Seq: %u\r\n\r\n",
                               (unsigned)jpeg_len, (unsigned)frame.seq);
        bool sent = (httpd_resp_send_chunk(req, part_hdr, hdr_len) == ESP_OK &&
                     httpd_resp_send_chunk(req, (const char *)jpeg, jpeg_len) == ESP_OK &&
                     httpd_resp_send_chunk(req, "\r\n", 2) == ESP_OK);
        rd_encoder_jpeg_unlock();
        if (!sent) {
            break;  // client disconnected
        }

        frames++;
        bytes += jpeg_len;
        int64_t now = esp_timer_get_time();
        if (now - stat_t0 >= 2000000) {
            uint32_t ms = (uint32_t)((now - stat_t0) / 1000);
            s_stat_fps_x10 = frames * 10000u / ms;
            s_stat_kbps = (uint32_t)((uint64_t)bytes * 8u / ms);
            frames = 0; bytes = 0;
            stat_t0 = now;
        }

        // Pace to fps_cap
        uint32_t spent_ms = (uint32_t)((now - t_frame) / 1000);
        if (spent_ms < frame_interval_ms) {
            vTaskDelay(pdMS_TO_TICKS(frame_interval_ms - spent_ms));
        }
    }

    display_local_capture_enable(false);
    s_stat_fps_x10 = 0;
    s_stat_kbps = 0;
    FMRB_LOGI(TAG, "MJPEG client disconnected");
    // Completing the async request only hands the socket back to the httpd
    // task's select(), with the chunked response left open: the client would
    // sit there with nothing coming. When the guard ended it, finish the
    // response (the last chunk) and close the session. The close is queued
    // before the completion, while the session is still ours (for_async_req):
    // queued after, the fd could already belong to a new connection. The
    // httpd task deletes the session from its work queue (closing the fd and
    // freeing the slot); the completion afterwards only frees this request's
    // copy and wakes select(), so the order is safe either way it runs.
    if (guard_ended) {
        httpd_resp_send_chunk(req, NULL, 0);
        int fd = httpd_req_to_sockfd(req);
        if (fd >= 0) httpd_sess_trigger_close(req->handle, fd);
    }
    httpd_req_async_handler_complete(req);
    atomic_store(&s_stream_busy, false);
    fmrb_task_delete_ex(NULL);
}

int rd_http_stream_state(void)
{
    if (rd_stream_has_clients())
        return 2;
    if (atomic_load(&s_stream_busy))
        return 1;
    return 0;
}

static esp_err_t stream_handler(httpd_req_t *req)
{
    if (!devctl_guard_admit(req)) return ESP_OK;
    bool expected = false;
    if (!atomic_compare_exchange_strong(&s_stream_busy, &expected, true)) {
        httpd_resp_set_status(req, "503 Service Unavailable");
        httpd_resp_set_type(req, "text/plain");
        httpd_resp_send(req, "stream busy (one client at a time)", -1);
        return ESP_OK;
    }

    httpd_req_t *async_req = NULL;
    if (httpd_req_async_handler_begin(req, &async_req) != ESP_OK) {
        atomic_store(&s_stream_busy, false);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, NULL);
        return ESP_FAIL;
    }
    if (xTaskCreatePinnedToCore(mjpeg_stream_task, "rd_mjpeg",
                                FMRB_RD_MJPEG_TASK_STACK_SIZE, async_req,
                                FMRB_RD_MJPEG_TASK_PRIORITY, NULL,
                                FMRB_RD_MJPEG_TASK_CORE) != pdPASS) {
        FMRB_LOGE(TAG, "failed to create mjpeg task");
        httpd_req_async_handler_complete(async_req);
        atomic_store(&s_stream_busy, false);
        return ESP_FAIL;
    }
    return ESP_OK;
}

// ---------------------------------------------------------------
// WebSocket: input + cursor metadata
// ---------------------------------------------------------------

static void ws_register_fd(int fd)
{
    portENTER_CRITICAL(&s_ws_lock);
    for (int i = 0; i < RD_WS_MAX_CLIENTS; i++) {
        if (s_ws_fds[i] == fd) goto out;
    }
    for (int i = 0; i < RD_WS_MAX_CLIENTS; i++) {
        if (s_ws_fds[i] < 0) { s_ws_fds[i] = fd; break; }
    }
out:
    portEXIT_CRITICAL(&s_ws_lock);
}

static void ws_unregister_fd(int fd)
{
    portENTER_CRITICAL(&s_ws_lock);
    for (int i = 0; i < RD_WS_MAX_CLIENTS; i++) {
        if (s_ws_fds[i] == fd) s_ws_fds[i] = -1;
    }
    portEXIT_CRITICAL(&s_ws_lock);
}

static esp_err_t ws_handler(httpd_req_t *req)
{
    if (req->method == HTTP_GET) {
        // The handshake has been answered already, so a refusal cannot be a
        // 401: say why in one frame and close (ESP_FAIL ends the session).
        // The tools ask GET /auth first, which can carry the reason.
        fmrb_rguard_verdict_t v = devctl_guard_verdict(req);
        if (v != FMRB_RGUARD_ALLOW) {
            char deny[288];
            int dn = snprintf(deny, sizeof(deny), "{\"t\":\"denied\",\"guard\":\"%s\",\"err\":\"%s\"}",
                              fmrb_rguard_verdict_name(v), fmrb_rguard_reason(v));
            httpd_ws_frame_t df = {
                .type = HTTPD_WS_TYPE_TEXT,
                .payload = (uint8_t *)deny,
                .len = (size_t)(dn < (int)sizeof(deny) ? dn : (int)sizeof(deny) - 1),
            };
            httpd_ws_send_frame(req, &df);
            return ESP_FAIL;
        }
        // Handshake done: greet with the screen size (the coordinates input
        // is sent in; 640x360 while a fullscreen app has the high-resolution
        // mode) and the stream geometry
        ws_register_fd(httpd_req_to_sockfd(req));
        // bw/bh: the base screen (the resolution Config chose), which the
        // page sizes its windowed view by, so that a fullscreen app's
        // high-resolution mode does not change how large the view is.
        int sw = 0, sh = 0;
        fmrb_host_get_screen_size(&sw, &sh);
        const fmrb_system_config_t *conf = fmrb_kernel_get_config();
        char info[128];
        int n = snprintf(info, sizeof(info),
                         "{\"t\":\"info\",\"w\":%d,\"h\":%d,\"bw\":%d,\"bh\":%d,"
                         "\"encw\":%u,\"h264\":%s}",
                         sw, sh, conf ? (int)conf->display_width : sw,
                         conf ? (int)conf->display_height : sh,
                         // The width the encoder pads this screen to (a
                         // multiple of 16), known before it is up.
                         (unsigned)((sw + 15) & ~15),
                         s_cfg.h264_enable ? "true" : "false");
        httpd_ws_frame_t f = {
            .type = HTTPD_WS_TYPE_TEXT,
            .payload = (uint8_t *)info,
            .len = (size_t)n,
        };
        httpd_ws_send_frame(req, &f);
        FMRB_LOGI(TAG, "WS client connected (fd=%d)", httpd_req_to_sockfd(req));
        return ESP_OK;
    }

    // Off since the handshake: no more input (devctl is closing the session).
    if (fmrb_rguard_state() == FMRB_RGUARD_CLOSED) {
        ws_unregister_fd(httpd_req_to_sockfd(req));
        return ESP_FAIL;
    }

    httpd_ws_frame_t frame = { 0 };
    esp_err_t err = httpd_ws_recv_frame(req, &frame, 0);
    if (err != ESP_OK) return err;

    if (frame.type == HTTPD_WS_TYPE_CLOSE) {
        ws_unregister_fd(httpd_req_to_sockfd(req));
        return ESP_OK;
    }
    if (frame.len == 0 || frame.len > 64) {
        return ESP_OK;  // ignore empty/oversized frames
    }

    uint8_t buf[64];
    frame.payload = buf;
    err = httpd_ws_recv_frame(req, &frame, frame.len);
    if (err != ESP_OK) return err;

    if (frame.type == HTTPD_WS_TYPE_BINARY) {
        if (buf[0] == RD_INPUT_MSG_KEYFRAME_REQ) {
            rd_stream_request_idr();
        } else {
            rd_input_handle(buf, frame.len);
        }
    }
    return ESP_OK;
}

// H.264 video WebSocket: connect registers the client with the streamer;
// inbound frames are only keyframe requests / close.
static esp_err_t ws_video_handler(httpd_req_t *req)
{
    int fd = httpd_req_to_sockfd(req);
    if (req->method == HTTP_GET) {
        // As /ws: refused after the handshake, so the session is just closed.
        if (devctl_guard_verdict(req) != FMRB_RGUARD_ALLOW) return ESP_FAIL;
        rd_stream_add_client(fd);
        return ESP_OK;
    }

    httpd_ws_frame_t frame = { 0 };
    esp_err_t err = httpd_ws_recv_frame(req, &frame, 0);
    if (err != ESP_OK) {
        rd_stream_remove_client(fd);
        return err;
    }
    if (frame.type == HTTPD_WS_TYPE_CLOSE) {
        rd_stream_remove_client(fd);
        return ESP_OK;
    }
    if (frame.len == 0 || frame.len > 16) return ESP_OK;

    uint8_t buf[16];
    frame.payload = buf;
    err = httpd_ws_recv_frame(req, &frame, frame.len);
    if (err != ESP_OK) return err;
    if (frame.type == HTTPD_WS_TYPE_BINARY &&
        buf[0] == RD_INPUT_MSG_KEYFRAME_REQ) {
        rd_stream_request_idr();
    }
    return ESP_OK;
}

// Cursor push: esp_timer -> httpd work queue -> async WS send
typedef struct {
    char json[64];
    size_t len;
} cursor_msg_t;

static void cursor_send_work(void *arg)
{
    cursor_msg_t *msg = (cursor_msg_t *)arg;
    int fds[RD_WS_MAX_CLIENTS];
    portENTER_CRITICAL(&s_ws_lock);
    memcpy(fds, s_ws_fds, sizeof(fds));
    portEXIT_CRITICAL(&s_ws_lock);

    for (int i = 0; i < RD_WS_MAX_CLIENTS; i++) {
        if (fds[i] < 0) continue;
        httpd_ws_frame_t f = {
            .type = HTTPD_WS_TYPE_TEXT,
            .payload = (uint8_t *)msg->json,
            .len = msg->len,
        };
        if (httpd_ws_send_frame_async(s_server, fds[i], &f) != ESP_OK) {
            ws_unregister_fd(fds[i]);
        }
    }
    free(msg);
}

static void cursor_timer_cb(void *arg)
{
    (void)arg;
    if (!s_server) return;

    bool any;
    portENTER_CRITICAL(&s_ws_lock);
    any = false;
    for (int i = 0; i < RD_WS_MAX_CLIENTS; i++) {
        if (s_ws_fds[i] >= 0) { any = true; break; }
    }
    portEXIT_CRITICAL(&s_ws_lock);
    if (!any) return;

    int x, y;
    bool v;
    display_local_get_cursor(&x, &y, &v);
    int sw = 0, sh = 0;
    fmrb_host_get_screen_size(&sw, &sh);
    if (x == s_last_cur_x && y == s_last_cur_y && v == s_last_cur_v &&
        sw == s_last_scr_w && sh == s_last_scr_h) return;
    s_last_cur_x = x; s_last_cur_y = y; s_last_cur_v = v;
    s_last_scr_w = sw; s_last_scr_h = sh;

    cursor_msg_t *msg = malloc(sizeof(cursor_msg_t));
    if (!msg) return;
    msg->len = (size_t)snprintf(msg->json, sizeof(msg->json),
                                "{\"t\":\"cur\",\"x\":%d,\"y\":%d,\"v\":%d,"
                                "\"w\":%d,\"h\":%d}",
                                x, y, v ? 1 : 0, sw, sh);
    if (httpd_queue_work(s_server, cursor_send_work, msg) != ESP_OK) {
        free(msg);
    }
}

// ---------------------------------------------------------------
// Status
// ---------------------------------------------------------------

static esp_err_t status_handler(httpd_req_t *req)
{
    char ip[16];
    wifi_get_ip_str(ip, sizeof(ip));
    // Which board this is (devctl_status_ident: the backup tools name a
    // board's directory from it, the tools key a paired PC's token by it),
    // whether the remote control needs pairing ("guard"), and the flash
    // layout and font image rake flash:app_sync checks (about 150 bytes).
    char ident[256] = "";
    devctl_status_ident(ident, sizeof(ident));
    char body[384];
    int n = snprintf(body, sizeof(body),
                     "{\"ip\":\"%s\",\"mode\":\"mjpeg\",\"streaming\":%s,"
                     "\"fps\":%u.%u,\"kbps\":%u%s}",
                     ip, atomic_load(&s_stream_busy) ? "true" : "false",
                     (unsigned)(s_stat_fps_x10 / 10),
                     (unsigned)(s_stat_fps_x10 % 10),
                     (unsigned)s_stat_kbps, ident);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, body, n);
}


// ---------------------------------------------------------------
// Server lifecycle
// ---------------------------------------------------------------

// Register and say so when it does not take. httpd_register_uri_handler
// returns ESP_ERR_HTTPD_HANDLERS_FULL rather than asserting, so ignoring it
// leaves a server that starts cleanly and 404s the route you just added.
static void rd_register_uri(const httpd_uri_t *uri)
{
    esp_err_t err = httpd_register_uri_handler(s_server, uri);
    if (err != ESP_OK) {
        FMRB_LOGE(TAG, "could not register %s: %d (raise max_uri_handlers?)",
                  uri->uri, err);
    }
}

fmrb_err_t rd_http_start(const rd_http_config_t *cfg)
{
    if (s_server) return FMRB_OK;
    if (!cfg) return FMRB_ERR_INVALID_PARAM;
    s_cfg = *cfg;
    atomic_store(&s_stop, false);
    for (int i = 0; i < RD_WS_MAX_CLIENTS; i++) s_ws_fds[i] = -1;

    // The JPEG encoder is not brought up here: its two buffers are about
    // 0.7 MB of PSRAM that a machine nobody watches never needs. The stream
    // brings it up for its first frame (every frame re-inits it at the
    // frame's own size anyway), and keeps it until rd_http_stop.

    httpd_config_t hcfg = HTTPD_DEFAULT_CONFIG();
    hcfg.core_id = FMRB_RD_HTTPD_TASK_CORE;
    hcfg.task_priority = FMRB_RD_HTTPD_TASK_PRIORITY;
    hcfg.stack_size = FMRB_RD_HTTPD_TASK_STACK_SIZE;
    hcfg.max_open_sockets = 7;
    hcfg.lru_purge_enable = true;
    // The default is 8 and the fixed set already uses 7 (index, remote.js,
    // keymap.js, stream, status, ws, ws_video). The dev control endpoints take
    // it over, and httpd_register_uri_handler answers ESP_ERR_HTTPD_HANDLERS_FULL
    // rather than complaining -- so the server came up looking healthy and every
    // one of the new routes returned 404. Sized with room to add more (the
    // dev file endpoints bring the count to 16; /fs/md5, /sys/reboot and the
    // checkpoint gem's three to 24, /fs/df to 25, /sys/gc to 26, /pair and
    // /auth to 28, /app/rescan to 29; /sys/info stays at 29, the two audio
    // readings becoming one wildcard route, devctl_http.c; /c6/update's two
    // are only in a build with FMRB_C6_UPDATE=1).
#ifdef FMRB_C6_UPDATE
    hcfg.max_uri_handlers = 31;
#else
    hcfg.max_uri_handlers = 30;
#endif
    hcfg.uri_match_fn = httpd_uri_match_wildcard;

    esp_err_t err = httpd_start(&s_server, &hcfg);
    if (err != ESP_OK) {
        FMRB_LOGE(TAG, "httpd_start failed: %d", err);
        if (rd_encoder_jpeg_lock(2000) == FMRB_OK) {
            rd_encoder_jpeg_deinit();
            rd_encoder_jpeg_unlock();
        }
        return FMRB_ERR_FAILED;
    }

    // The remote control endpoints live in drivers/devctl so Retro can have
    // them without this file, which needs the P4 display and the JPEG
    // encoder. It announces itself; saying so again here would print the line
    // twice. A release build arms the guard there, so it comes first: no
    // window in which /stream or /ws is registered and the guard is not.
    devctl_http_register(s_server);

    static const httpd_uri_t uri_index = {
        .uri = "/", .method = HTTP_GET, .handler = asset_handler };
    static const httpd_uri_t uri_js = {
        .uri = "/remote.js", .method = HTTP_GET, .handler = asset_handler };
    static const httpd_uri_t uri_keymap = {
        .uri = "/keymap.js", .method = HTTP_GET, .handler = asset_handler };
    static const httpd_uri_t uri_stream = {
        .uri = "/stream", .method = HTTP_GET, .handler = stream_handler };
    static const httpd_uri_t uri_status = {
        .uri = "/status", .method = HTTP_GET, .handler = status_handler };
    static const httpd_uri_t uri_ws = {
        .uri = "/ws", .method = HTTP_GET, .handler = ws_handler,
        .is_websocket = true };
    static const httpd_uri_t uri_ws_video = {
        .uri = "/ws_video", .method = HTTP_GET, .handler = ws_video_handler,
        .is_websocket = true };

    rd_register_uri(&uri_index);
    rd_register_uri(&uri_js);
    rd_register_uri(&uri_keymap);
    rd_register_uri(&uri_stream);
    rd_register_uri(&uri_status);
    rd_register_uri(&uri_ws);
    if (s_cfg.h264_enable) {
        rd_register_uri(&uri_ws_video);
        rd_stream_config_t scfg = {
            .fps_cap = s_cfg.fps_cap,
            .gop = s_cfg.h264_gop,
            .bitrate = s_cfg.h264_bitrate,
        };
        rd_stream_init(&scfg, s_server);
    }

    const esp_timer_create_args_t targs = {
        .callback = cursor_timer_cb,
        .name = "rd_cursor",
    };
    esp_timer_create(&targs, &s_cursor_timer);
    esp_timer_start_periodic(s_cursor_timer, RD_CURSOR_PERIOD_MS * 1000);

    char ip[16];
    wifi_get_ip_str(ip, sizeof(ip));
    FMRB_LOGI(TAG, "Remote desktop ready: http://%s/ (fps_cap=%u q=%u)",
              ip, s_cfg.fps_cap, s_cfg.jpeg_quality);
    return FMRB_OK;
}

void rd_http_disable_h264(void)
{
    if (s_cfg.h264_enable) {
        s_cfg.h264_enable = false;
        FMRB_LOGW(TAG, "H.264 disabled at runtime, viewers fall back to MJPEG");
    }
}

void rd_http_stop(void)
{
    atomic_store(&s_stop, true);
    // Wait for the detached MJPEG task to complete its async request
    // before tearing the server down
    while (atomic_load(&s_stream_busy)) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    if (s_cursor_timer) {
        esp_timer_stop(s_cursor_timer);
        esp_timer_delete(s_cursor_timer);
        s_cursor_timer = NULL;
    }
    if (s_server) {
        httpd_stop(s_server);
        s_server = NULL;
    }
    if (rd_encoder_jpeg_lock(2000) == FMRB_OK) {
        rd_encoder_jpeg_deinit();
        rd_encoder_jpeg_unlock();
    }
}
