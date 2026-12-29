// The StackChan's HTTP API on devctl's server (fmrb_stackchan.h,
// doc/stackchan/plan.md 4.3): token, sizes and the hand-over to the Ruby app.
//
//   GET  /status   no token (devctl_task.c; this file adds the robot's part)
//   POST /face     {"face":"happy"}, Authorization: Bearer <token>
//   POST /look     {"yaw_deg":-30,"pitch_deg":50,"speed":50}
//   POST /gesture  {"gesture":"nod"}
//   POST /led      {"r":0,"g":40,"b":40}, {"off":true}, "pattern":"blink"
//   POST /say      {"text":"...","duration_ms":5000}
//   POST /image[?duration_ms=10000]   a JPEG or PNG; decoded here
//                  (stackchan_decode.cpp), the app is told that it waits
//   POST /speak    a WAV, checked here (stackchan_sound.c); as /image
//   POST /volume   {"percent":30}
//   POST /beep     {"freq_hz":880,"duration_ms":200}
//   GET  /camera   a JPEG of what the camera sees; ?test=1 its colour bars
//   GET  /record?seconds=5    1 to 30 seconds of the microphones, a WAV
//                  both with the token, and by a task of their own
//                  (stackchan_take.c); the app only shows that it goes on
//   GET  /touch    no token: the head's three zones (stackchan_touch.c)
//   GET  /events[?since=12]   no token: what has happened there, at once
//   GET  /servo    no token: the servos' state and numbers
//   POST /servo/arm[?dps=15]  POST /servo/relax  POST /servo/off
//                  this file and stackchan_head.c alone, no app in it
//
// Every answer is JSON, a refusal {"ok":false,"error":"..."}. The app decides
// what a body means and answers for it; this side only knows the path.
//
// The server is one task with one request in it at a time, so one request at
// most is on its way to the app: the box (stackchan_rules.h).

#include "fmrb_stackchan.h"
#include "stackchan_ear.h"
#include "stackchan_events.h"
#include "stackchan_head.h"
#include "stackchan_led.h"
#include "stackchan_picture.h"
#include "stackchan_rules.h"
#include "stackchan_sound.h"
#include "stackchan_take.h"
#include "stackchan_touch.h"
#include "stackchan_watch.h"

#include "display_local_task.h"
#include "fmrb_app.h"
#include "fmrb_attr.h"
#include "fmrb_hal_time.h"
#include "fmrb_kernel.h"
#include "fmrb_log.h"
#include "fmrb_rtos.h"
#include "fmrb_toml.h"

#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_wifi.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "stackchan";

#define FIRMWARE_NAME   "stackchan-control 0.1.0"
#define SECRETS_PATH    "/home/secrets.toml"
#define APP_WAIT_MS     2000
// For the whole body: under the watch's limit for the server (stackchan_rules.h).
#define BODY_WAIT_MS    30000
#define IMAGE_MS        10000
#define IMAGE_MS_MAX    60000
// A refused body up to this size is read and thrown away by the server, so
// the client surely sees the answer; a larger one ends the connection.
#define DRAIN_MAX       (256 * 1024)
#define DRAIN_WAIT_MS   5000
#define RECORDING       "a recording is being made"

typedef struct {
    const char *path;
    size_t      max_body;   // below SC_BODY_CAP
    bool        sounds;     // not during a recording
} route_t;

static const route_t s_routes[] = {
    { "/face", 1024, false },
    { "/look", 1024, false },
    { "/gesture", 1024, false },
    { "/led", 1024, false },
    { "/say", SC_BODY_CAP - 1, false },   // 200 characters, each as two \uXXXX
    { "/volume", 1024, false },
    { "/beep", 1024, true },
};
#define ROUTE_COUNT ((int)(sizeof(s_routes) / sizeof(s_routes[0])))

// s_lock guards s_box, s_face and s_showing. Both semaphores are made by the first app
// that serves; until then the server refuses with 503 and touches neither.
// The rest is in external RAM.
static fmrb_semaphore_t s_lock;
static fmrb_semaphore_t s_answered;
static fmrb_semaphore_t s_led_lock;   // guards s_led and s_led_held
FMRB_EXT_RAM_BSS_ATTR static sc_box_t s_box;
FMRB_EXT_RAM_BSS_ATTR static char s_face[16];
FMRB_EXT_RAM_BSS_ATTR static char s_showing[16];
// The server's own (one task, too large for its stack) and the app's.
FMRB_EXT_RAM_BSS_ATTR static char s_in[SC_BODY_CAP];
FMRB_EXT_RAM_BSS_ATTR static char s_out[SC_ANSWER_CAP];

// memset on a buffer nobody reads again may be compiled away.
static void wipe(void *p, size_t n)
{
    volatile char *v = p;
    while (n--) *v++ = 0;
}

static void lock(void)   { fmrb_semaphore_take(s_lock, FMRB_TICK_MAX); }
static void unlock(void) { fmrb_semaphore_give(s_lock); }

/* ---- the server's side ---- */

static const char *status_line(int status)
{
    switch (status) {
    case 200: return "200 OK";
    case 400: return "400 Bad Request";
    case 401: return "401 Unauthorized";
    case 404: return "404 Not Found";
    case 405: return "405 Method Not Allowed";
    case 408: return "408 Request Timeout";
    case 409: return "409 Conflict";
    case 411: return "411 Length Required";
    case 413: return "413 Content Too Large";
    case 503: return "503 Service Unavailable";
    default:  return "500 Internal Server Error";
    }
}

static esp_err_t send_json(httpd_req_t *req, int status, const char *json)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_status(req, status_line(status));
    return httpd_resp_sendstr(req, json);
}

static esp_err_t refuse(httpd_req_t *req, int status, const char *error)
{
    char body[96];
    snprintf(body, sizeof(body), "{\"ok\":false,\"error\":\"%s\"}", error);
    FMRB_LOGI(TAG, "%s: %d %s", req->uri, status, error);
    if (status == 401) httpd_resp_set_hdr(req, "WWW-Authenticate", "Bearer");
    const esp_err_t r = send_json(req, status, body);
    return req->content_len > DRAIN_MAX ? ESP_FAIL : r;
}

// The board's token, zero-filled. Read each time: it is changed by writing the
// file. False when there is none.
static bool board_token(char out[SC_TOKEN_CAP])
{
    memset(out, 0, SC_TOKEN_CAP);
    char err[64];
    bool found = false;
    toml_table_t *root = fmrb_toml_load_file_found(SECRETS_PATH, err, sizeof(err), &found);
    if (!root) {
        // err is not logged: it may quote the file.
        if (found) FMRB_LOGW(TAG, "%s cannot be read as TOML", SECRETS_PATH);
        return false;
    }
    const toml_table_t *t = toml_table_in(root, "stackchan");
    toml_datum_t d = { 0 };
    if (t) d = toml_string_in(t, "token");
    bool ok = false;
    if (d.ok) {
        const size_t n = strlen(d.u.s);
        if (n > 0 && n < SC_TOKEN_CAP) {
            memcpy(out, d.u.s, n);
            ok = true;
        }
        wipe(d.u.s, n);
        fmrb_toml_xfree(d.u.s);
    }
    toml_free(root);
    return ok;
}

static bool authorized(httpd_req_t *req)
{
    char header[SC_TOKEN_CAP + 16];
    char given[SC_TOKEN_CAP], want[SC_TOKEN_CAP];
    const bool sent = httpd_req_get_hdr_value_str(req, "Authorization", header, sizeof(header)) == ESP_OK;
    const bool form = sc_bearer(sent ? header : NULL, given);
    const bool set = board_token(want);
    const bool same = sc_token_equal(given, want);
    wipe(header, sizeof(header));
    wipe(given, sizeof(given));
    wipe(want, sizeof(want));
    return form && set && same;
}

esp_err_t stackchan_api_refuse(httpd_req_t *req, int status, const char *error) { return refuse(req, status, error); }

// Takes what is on its way for a while: closed at once, the sender (of a
// photograph, say) would see the connection fail and not this answer.
static esp_err_t refuse_unread(httpd_req_t *req, int status, const char *error)
{
    refuse(req, status, error);
    const uint32_t t0 = (uint32_t)fmrb_hal_time_get_ms();
    size_t got = 0;
    while (got < req->content_len && (uint32_t)fmrb_hal_time_get_ms() - t0 < DRAIN_WAIT_MS) {
        const int n = httpd_req_recv(req, s_in, sizeof(s_in));
        if (n <= 0) return ESP_FAIL;
        got += (size_t)n;
    }
    return got < req->content_len ? ESP_FAIL : ESP_OK;
}

// Token and size. False when the request has been refused; *r then.
static bool admitted(httpd_req_t *req, size_t max_body, esp_err_t *r)
{
    if (!authorized(req)) {
        *r = refuse(req, 401, "unauthorized");
    } else if (httpd_req_get_hdr_value_len(req, "Transfer-Encoding") > 0) {
        refuse(req, 411, "a Content-Length is needed");
        *r = ESP_FAIL;
    } else if (req->content_len > max_body) {
        *r = refuse_unread(req, 413, "the body is too large");
    } else {
        return true;
    }
    return false;
}

static bool receive(httpd_req_t *req, char *to)
{
    const uint32_t t0 = (uint32_t)fmrb_hal_time_get_ms();
    size_t got = 0;
    int quiet = 0;
    while (got < req->content_len) {
        const int n = httpd_req_recv(req, to + got, req->content_len - got);
        const bool slow = (uint32_t)fmrb_hal_time_get_ms() - t0 > BODY_WAIT_MS;
        if (n == HTTPD_SOCK_ERR_TIMEOUT && ++quiet < 2 && !slow) continue;
        if (n > 0) got += (size_t)n;
        if (n <= 0 || (slow && got < req->content_len)) {
            if (n > 0 || n == HTTPD_SOCK_ERR_TIMEOUT) refuse(req, 408, "the body did not arrive");
            return false;
        }
    }
    return true;
}

// Hands the request to the app and sends what it answers.
static esp_err_t ask_app(httpd_req_t *req, const char *path, const char *body, size_t len)
{
    if (stackchan_watch_app_id() < 0) return refuse(req, 503, "the app is not running");
    fmrb_semaphore_take(s_answered, 0);   // an answer that came as the last wait ended
    lock();
    const uint32_t id = sc_box_ask(&s_box, path, body, len);
    unlock();
    if (!id) return refuse(req, 500, "the request does not fit");
    const uint32_t t0 = (uint32_t)fmrb_hal_time_get_ms();
    fmrb_semaphore_take(s_answered, FMRB_MS_TO_TICKS(APP_WAIT_MS));
    lock();
    const bool ok = sc_box_finish(&s_box, id);
    const int status = s_box.status;
    if (ok) memcpy(s_out, s_box.answer, sizeof(s_out));
    unlock();
    if (!ok) return refuse(req, 503, "the app did not answer");
    FMRB_LOGI(TAG, "%s: %d in %" PRIu32 " ms", path, status, (uint32_t)fmrb_hal_time_get_ms() - t0);
    return send_json(req, status, s_out);
}

static esp_err_t post_handler(httpd_req_t *req)
{
    const route_t *route = req->user_ctx;
    esp_err_t r;
    if (!admitted(req, route->max_body, &r)) return r;
    if (!receive(req, s_in)) return ESP_FAIL;
    if (route->sounds && stackchan_sound_held()) return refuse(req, 409, RECORDING);
    return ask_app(req, route->path, s_in, req->content_len);
}

/* ---- a picture, a sound ---- */

// As admitted, for a body that is a file: there has to be one.
static bool file_admitted(httpd_req_t *req, size_t max_body, esp_err_t *r)
{
    if (!admitted(req, max_body, r)) return false;
    if (httpd_req_get_hdr_value_len(req, "Content-Length") == 0) {
        refuse(req, 411, "a Content-Length is needed");
        *r = ESP_FAIL;
        return false;
    }
    if (req->content_len == 0) {
        *r = refuse(req, 400, "the body is empty");
        return false;
    }
    return true;
}

// The body in external RAM, the caller's to free. NULL when that failed; *r then.
static uint8_t *take_file(httpd_req_t *req, esp_err_t *r)
{
    char *file = heap_caps_malloc(req->content_len, MALLOC_CAP_SPIRAM);
    if (!file) {
        *r = refuse(req, 503, "no memory for the file");
        return NULL;
    }
    if (!receive(req, file)) {
        heap_caps_free(file);
        *r = ESP_FAIL;
        return NULL;
    }
    return (uint8_t *)file;
}

// ?duration_ms=, IMAGE_MS without one. -1 when it is not a number above 0.
static long image_ms(httpd_req_t *req)
{
    char query[64], text[12];
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK) {
        return httpd_req_get_url_query_len(req) < sizeof(query) ? IMAGE_MS : -1;
    }
    const esp_err_t r = httpd_query_key_value(query, "duration_ms", text, sizeof(text));
    if (r == ESP_ERR_NOT_FOUND) return IMAGE_MS;
    char *end;
    const long ms = r == ESP_OK ? strtol(text, &end, 10) : -1;
    if (r != ESP_OK || end == text || *end != '\0' || ms <= 0) return -1;
    return ms > IMAGE_MS_MAX ? IMAGE_MS_MAX : ms;
}

static esp_err_t image_handler(httpd_req_t *req)
{
    esp_err_t r;
    if (!file_admitted(req, SC_PICTURE_BODY, &r)) return r;
    const long ms = image_ms(req);
    if (ms < 0) return refuse(req, 400, "duration_ms is a number above 0");
    uint8_t *file = take_file(req, &r);
    if (!file) return r;
    int status = 0;
    const char *why = stackchan_picture_put(file, req->content_len, &status);
    heap_caps_free(file);
    if (why) return refuse(req, status, why);
    char body[32];
    const int n = snprintf(body, sizeof(body), "{\"duration_ms\":%ld}", ms);
    r = ask_app(req, "/image", body, (size_t)n);
    int w, h;
    stackchan_picture_free(stackchan_picture_take(&w, &h));   // the app did not want it
    return r;
}

static const httpd_uri_t s_image_uri = { .uri = "/image", .method = HTTP_POST, .handler = image_handler };

static esp_err_t speak_handler(httpd_req_t *req)
{
    esp_err_t r;
    if (!file_admitted(req, SC_SOUND_BODY, &r)) return r;
    if (stackchan_sound_held()) return refuse_unread(req, 409, RECORDING);
    uint8_t *file = take_file(req, &r);
    if (!file) return r;
    int status = 0;
    const char *why = stackchan_sound_put(file, req->content_len, &status);   // takes it
    if (why) return refuse(req, status, why);
    r = ask_app(req, "/speak", "{}", 2);
    stackchan_sound_drop();   // the app did not play it
    return r;
}

static const httpd_uri_t s_speak_uri = { .uri = "/speak", .method = HTTP_POST, .handler = speak_handler };

/* ---- the camera, the microphones, the head's touch ---- */

// A number of the query. False when it is there and not one of min to max, or
// not there and needed.
static bool query_number(httpd_req_t *req, const char *name, uint32_t min, uint32_t max, bool needed, uint32_t *out)
{
    char query[64], text[16];
    if (httpd_req_get_url_query_len(req) == 0) return !needed;
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK) return false;
    const esp_err_t r = httpd_query_key_value(query, name, text, sizeof(text));
    if (r == ESP_ERR_NOT_FOUND) return !needed;
    return r == ESP_OK && sc_query_number(text, min, max, out);
}

static esp_err_t take(httpd_req_t *req, sc_take_t what, uint32_t amount)
{
    int status;
    const char *why = stackchan_take_begin(req, what, amount, &status);
    return why ? refuse(req, status, why) : ESP_OK;
}

static esp_err_t camera_handler(httpd_req_t *req)
{
    if (!authorized(req)) return refuse(req, 401, "unauthorized");
    uint32_t test = 0;
    if (!query_number(req, "test", 0, 1, false, &test)) return refuse(req, 400, "test is 0 or 1");
    return take(req, SC_TAKE_PHOTO, test);
}

static esp_err_t record_handler(httpd_req_t *req)
{
    if (!authorized(req)) return refuse(req, 401, "unauthorized");
    uint32_t seconds;
    if (!query_number(req, "seconds", 1, SC_EAR_SECONDS, true, &seconds)) {
        return refuse(req, 400, "seconds is 1 to 30");
    }
    return take(req, SC_TAKE_RECORDING, seconds);
}

static esp_err_t touch_handler(httpd_req_t *req)
{
    if (stackchan_watch_app_id() < 0) return refuse(req, 503, "the app is not running");
    char body[128];
    const char *why;
    return stackchan_touch_answer(body, sizeof(body), &why) ? send_json(req, 200, body) : refuse(req, 503, why);
}

static esp_err_t events_handler(httpd_req_t *req)
{
    FMRB_EXT_RAM_BSS_ATTR static char body[SC_EVENTS_JSON_CAP];
    uint32_t since = 0;
    if (!query_number(req, "since", 0, UINT32_MAX, false, &since)) return refuse(req, 400, "since is an event's id");
    if (!stackchan_touch_events(since, body, sizeof(body))) return refuse(req, 500, "the events do not fit");
    return send_json(req, 200, body);
}

static const httpd_uri_t s_sense_uris[] = {
    { .uri = "/camera", .method = HTTP_GET, .handler = camera_handler },
    { .uri = "/record", .method = HTTP_GET, .handler = record_handler },
    { .uri = "/touch", .method = HTTP_GET, .handler = touch_handler },
    { .uri = "/events", .method = HTTP_GET, .handler = events_handler },
};
#define SENSE_URI_COUNT ((int)(sizeof(s_sense_uris) / sizeof(s_sense_uris[0])))

/* ---- the servos: a person's commands, no app needed to stop ---- */

static esp_err_t servo_json(httpd_req_t *req)
{
    char body[SC_ANSWER_CAP];
    stackchan_head_json(body, sizeof(body));
    return send_json(req, 200, body);
}

static esp_err_t servo_arm(httpd_req_t *req)
{
    if (!authorized(req)) return refuse(req, 401, "unauthorized");
    char query[32], dps[8];
    float cap = SC_DPS_SLOW;
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK &&
        httpd_query_key_value(query, "dps", dps, sizeof(dps)) == ESP_OK) {
        cap = (float)atoi(dps);
    }
    const char *why = stackchan_head_arm(cap);
    return why ? refuse(req, 503, why) : servo_json(req);
}

static esp_err_t servo_relax(httpd_req_t *req)
{
    if (!authorized(req)) return refuse(req, 401, "unauthorized");
    return stackchan_head_relax() ? servo_json(req) : refuse(req, 500, "not confirmed: turn them off");
}

static esp_err_t servo_off(httpd_req_t *req)
{
    if (!authorized(req)) return refuse(req, 401, "unauthorized");
    return stackchan_head_off() ? servo_json(req) : refuse(req, 500, "not confirmed: use the power button");
}

static const httpd_uri_t s_servo_uris[] = {
    { .uri = "/servo", .method = HTTP_GET, .handler = servo_json },
    { .uri = "/servo/arm", .method = HTTP_POST, .handler = servo_arm },
    { .uri = "/servo/relax", .method = HTTP_POST, .handler = servo_relax },
    { .uri = "/servo/off", .method = HTTP_POST, .handler = servo_off },
};
#define SERVO_URI_COUNT ((int)(sizeof(s_servo_uris) / sizeof(s_servo_uris[0])))

static esp_err_t not_found(httpd_req_t *req, httpd_err_code_t err)
{
    (void)err;
    refuse(req, 404, "no such path");
    return ESP_FAIL;   // the connection ends: its body is not read
}

static esp_err_t not_allowed(httpd_req_t *req, httpd_err_code_t err)
{
    (void)err;
    refuse(req, 405, "not with this method");
    return ESP_FAIL;
}

int stackchan_api_route_count(void) { return ROUTE_COUNT + 2 + SENSE_URI_COUNT + SERVO_URI_COUNT; }

fmrb_err_t stackchan_api_start(void *server)
{
    for (int i = 0; i < ROUTE_COUNT; i++) {
        const httpd_uri_t uri = {
            .uri = s_routes[i].path, .method = HTTP_POST, .handler = post_handler,
            .user_ctx = (void *)&s_routes[i],
        };
        const esp_err_t r = httpd_register_uri_handler(server, &uri);
        if (r != ESP_OK) FMRB_LOGE(TAG, "%s not registered: %d", s_routes[i].path, r);
    }
    if (httpd_register_uri_handler(server, &s_image_uri) != ESP_OK) FMRB_LOGE(TAG, "/image not registered");
    if (httpd_register_uri_handler(server, &s_speak_uri) != ESP_OK) FMRB_LOGE(TAG, "/speak not registered");
    for (int i = 0; i < SENSE_URI_COUNT; i++) {
        const esp_err_t r = httpd_register_uri_handler(server, &s_sense_uris[i]);
        if (r != ESP_OK) FMRB_LOGE(TAG, "%s not registered: %d", s_sense_uris[i].uri, r);
    }
    for (int i = 0; i < SERVO_URI_COUNT; i++) {
        const esp_err_t r = httpd_register_uri_handler(server, &s_servo_uris[i]);
        if (r != ESP_OK) FMRB_LOGE(TAG, "%s not registered: %d", s_servo_uris[i].uri, r);
    }
    httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, not_found);
    httpd_register_err_handler(server, HTTPD_405_METHOD_NOT_ALLOWED, not_allowed);
    stackchan_watch_server(server);
    char token[SC_TOKEN_CAP];
    const bool set = board_token(token);
    wipe(token, sizeof(token));
    FMRB_LOGI(TAG, "API: %d route(s), token %s", stackchan_api_route_count(),
              set ? "set" : "missing: every POST, /camera and /record are refused (" SECRETS_PATH ", [stackchan] token)");
    return FMRB_OK;
}

/* ---- GET /status ---- */

// The AXP2101 power chip, on the display's I2C bus. Read only: this code never
// writes to it (doc/stackchan/plan.md 7).
#define AXP2101_ADDR     0x34
#define AXP2101_STATUS1  0x00   // bit 3: a battery is there
#define AXP2101_PERCENT  0xA4
#define I2C_HZ           400000

static bool axp_read(uint8_t reg, uint8_t *value)
{
    return display_local_i2c_write(AXP2101_ADDR, &reg, 1, I2C_HZ) == FMRB_OK &&
           display_local_i2c_read(AXP2101_ADDR, value, 1, I2C_HZ) == FMRB_OK;
}

static int battery_percent(void)
{
    uint8_t st, pct;
    if (!axp_read(AXP2101_STATUS1, &st) || !(st & 0x08)) return -1;
    if (!axp_read(AXP2101_PERCENT, &pct) || pct > 100) return -1;
    return pct;
}

size_t stackchan_api_status(char *out, size_t cap)
{
    char battery[8] = "null", rssi[8] = "null", face[20] = "null", showing[20] = "null";
    const int pct = battery_percent();
    if (pct >= 0) snprintf(battery, sizeof(battery), "%d", pct);
    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) snprintf(rssi, sizeof(rssi), "%d", ap.rssi);
    if (stackchan_watch_app_id() >= 0) {
        lock();
        if (s_face[0]) snprintf(face, sizeof(face), "\"%s\"", s_face);
        if (s_showing[0]) snprintf(showing, sizeof(showing), "\"%s\"", s_showing);
        unlock();
    }
    char yaw[12] = "null", pitch[12] = "null";
    float deg[SC_AXES];
    if (stackchan_head_angles(deg)) {
        snprintf(yaw, sizeof(yaw), "%.1f", (double)deg[SC_YAW]);
        snprintf(pitch, sizeof(pitch), "%.1f", (double)deg[SC_PITCH]);
    }
    const int n = snprintf(out, cap,
                           "\"ok\":true,\"firmware\":\"" FIRMWARE_NAME "\",\"uptime_ms\":%" PRIu64
                           ",\"wifi_rssi\":%s,\"battery_percent\":%s,\"yaw_deg\":%s,\"pitch_deg\":%s,"
                           "\"face\":%s,\"showing\":%s,\"speaking\":%s,\"volume\":%d,",
                           fmrb_hal_time_get_ms(), rssi, battery, yaw, pitch, face, showing,
                           stackchan_sound_playing() ? "true" : "false", stackchan_sound_volume());
    if (n < 0 || (size_t)n >= cap) {
        out[0] = '\0';
        return 0;
    }
    return (size_t)n;
}

/* ---- the app's side ---- */

fmrb_err_t stackchan_api_serve(void)
{
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (!ctx || ctx->type != APP_TYPE_USER_APP) return FMRB_ERR_INVALID_STATE;
    if (!s_lock) s_lock = fmrb_semaphore_create_mutex();
    if (!s_answered) s_answered = fmrb_semaphore_create_binary();
    if (!s_led_lock) s_led_lock = fmrb_semaphore_create_mutex();
    if (!s_lock || !s_answered || !s_led_lock) return FMRB_ERR_NO_MEMORY;
    if (stackchan_sound_init() != FMRB_OK || stackchan_touch_init() != FMRB_OK) return FMRB_ERR_NO_MEMORY;
    stackchan_watch_app(ctx);
    FMRB_LOGI(TAG, "%s answers the API", ctx->app_name);
    return FMRB_OK;
}

// Only the app that serves: another one must not keep it alive or take its
// requests.
static bool is_serving(void)
{
    const fmrb_app_task_context_t *ctx = fmrb_current();
    return ctx && stackchan_watch_app_id() == ctx->app_id;
}

void stackchan_api_beat(void)
{
    const fmrb_app_task_context_t *ctx = fmrb_current();
    if (ctx && stackchan_watch_app_id() == ctx->app_id) stackchan_watch_beat();
}

bool stackchan_api_take(uint32_t *id, const char **path, const char **body, size_t *len)
{
    // The app's copy: the server may put the next request in while it reads.
    FMRB_EXT_RAM_BSS_ATTR static char taken_path[SC_PATH_CAP];
    FMRB_EXT_RAM_BSS_ATTR static char taken_body[SC_BODY_CAP];
    if (!is_serving()) return false;
    lock();
    const bool ok = sc_box_take(&s_box);
    if (ok) {
        *id = s_box.id;
        *len = s_box.body_len;
        memcpy(taken_path, s_box.path, sizeof(taken_path));
        memcpy(taken_body, s_box.body, s_box.body_len + 1);
    }
    unlock();
    *path = taken_path;
    *body = taken_body;
    return ok;
}

bool stackchan_api_answer(uint32_t id, int status, const char *json, size_t len)
{
    if (!is_serving()) return false;
    lock();
    const bool ok = sc_box_answer(&s_box, id, status, json, len);
    unlock();
    if (ok) fmrb_semaphore_give(s_answered);
    return ok;
}

static bool set_word(char *word, const char *name)
{
    size_t n = 0;
    for (; name[n]; n++) {
        const char c = name[n];
        if (n >= sizeof(s_face) - 1 || !((c >= 'a' && c <= 'z') || c == '_')) return false;
    }
    if (!is_serving()) return true;
    lock();
    memcpy(word, name, n + 1);
    unlock();
    return true;
}

bool stackchan_api_set_face(const char *name) { return set_word(s_face, name); }
bool stackchan_api_set_showing(const char *name) { return set_word(s_showing, name); }

/* ---- the speaker ---- */

int stackchan_speak(void) { return is_serving() ? stackchan_sound_speak() : -1; }
bool stackchan_beep(int hz, int ms) { return is_serving() && stackchan_sound_beep(hz, ms); }
void stackchan_set_volume(int percent) { if (is_serving()) stackchan_sound_set_volume(percent); }
int stackchan_mouth(void) { return stackchan_sound_mouth(); }

/* ---- the LEDs, on the PY32 the servos' power is on too ---- */

#define PY32_ADDR 0x6F
#define PY32_HZ   100000

static bool py32_write(const uint8_t *frame, size_t len)
{
    return display_local_i2c_write(PY32_ADDR, frame, len, PY32_HZ) == FMRB_OK;
}

FMRB_EXT_RAM_BSS_ATTR static sc_led_t s_led;
FMRB_EXT_RAM_BSS_ATTR static volatile bool s_led_held;   // a photograph's or a recording's colour

#define LED_HOLD_MS 1000

// One step towards the colour. *there: the LEDs have it.
static bool led_step(int r, int g, int b, bool *there)
{
    static const sc_led_bus_t bus = { py32_write, stackchan_py32_read };
    const bool ok = sc_led_show(&s_led, &bus, (uint32_t)fmrb_hal_time_get_ms(), r, g, b);
    *there = ok && s_led.known && s_led.shown == sc_led_565(r, g, b);
    return ok;
}

bool stackchan_led_hold(int r, int g, int b)
{
    const uint32_t t0 = (uint32_t)fmrb_hal_time_get_ms();
    bool there = false;
    while (!there && (uint32_t)fmrb_hal_time_get_ms() - t0 < LED_HOLD_MS) {
        fmrb_semaphore_take(s_led_lock, FMRB_TICK_MAX);
        s_led_held = true;
        led_step(r, g, b, &there);
        fmrb_semaphore_give(s_led_lock);
        if (!there) fmrb_task_delay_ms(20);
    }
    return there;
}

// The app writes its own colour at its next update; without one they go out.
void stackchan_led_release(void)
{
    if (stackchan_watch_app_id() < 0) stackchan_led_hold(0, 0, 0);
    s_led_held = false;
}

bool stackchan_led_show(int r, int g, int b)
{
    FMRB_EXT_RAM_BSS_ATTR static bool failing;
    if (!is_serving()) return false;
    fmrb_semaphore_take(s_led_lock, FMRB_TICK_MAX);
    bool there;
    const bool ok = s_led_held || led_step(r, g, b, &there);
    fmrb_semaphore_give(s_led_lock);
    if (!ok && !failing) FMRB_LOGW(TAG, "LEDs: the PY32 does not take a write");
    failing = !ok;
    return ok;
}

/* ---- the camera, the microphones, the head's touch ---- */

int stackchan_taking(void) { return is_serving() ? (int)stackchan_take_look() : 0; }
bool stackchan_touch(uint8_t level[3]) { return is_serving() && stackchan_touch_look(level); }

/* ---- a finger on the screen, and the setup mode it can ask for ---- */

bool stackchan_screen(int *x, int *y)
{
    int16_t tx, ty;
    if (!is_serving() || display_local_get_touch(&tx, &ty) <= 0) return false;
    *x = tx;
    *y = ty;
    return true;
}

bool stackchan_can_setup(void) { return is_serving() && fmrb_kernel_setup_capable(); }

void stackchan_setup(void)
{
    if (!stackchan_can_setup()) return;
    FMRB_LOGI(TAG, "restarting into the setup mode");
    stackchan_led_hold(0, 0, 0);
    fmrb_task_delay_ms(200);   // let the log and the last picture out
    fmrb_kernel_ask_setup();
    stackchan_watch_restart();
}
