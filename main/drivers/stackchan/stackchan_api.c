// The StackChan's HTTP API on devctl's server (fmrb_stackchan.h,
// doc/stackchan/plan.md 4.3): token, sizes and the hand-over to the Ruby app.
//
//   GET  /status   no token (devctl_task.c; this file adds the robot's part)
//   POST /face     {"face":"happy"}, Authorization: Bearer <token>
//   POST /look     {"yaw_deg":-30,"pitch_deg":50,"speed":50}
//   POST /gesture  {"gesture":"nod"}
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
#include "stackchan_head.h"
#include "stackchan_rules.h"
#include "stackchan_watch.h"

#include "display_local_task.h"
#include "fmrb_app.h"
#include "fmrb_attr.h"
#include "fmrb_hal_time.h"
#include "fmrb_log.h"
#include "fmrb_rtos.h"
#include "fmrb_toml.h"

#include "esp_http_server.h"
#include "esp_wifi.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "stackchan";

#define FIRMWARE_NAME   "stackchan-control 0.1.0"
#define SECRETS_PATH    "/home/secrets.toml"
#define OWN_PATH        "/home/stackchan.toml"
#define APP_WAIT_MS     2000
// A refused body up to this size is read and thrown away by the server, so
// the client surely sees the answer; a larger one ends the connection.
#define DRAIN_MAX       (256 * 1024)

typedef struct {
    const char *path;
    size_t      max_body;   // below SC_BODY_CAP
} route_t;

static const route_t s_routes[] = {
    { "/face", 1024 },
    { "/look", 1024 },
    { "/gesture", 1024 },
};
#define ROUTE_COUNT ((int)(sizeof(s_routes) / sizeof(s_routes[0])))

// s_lock guards s_box and s_face. Both semaphores are made by the first app
// that serves; until then the server refuses with 503 and touches neither.
// The rest is in external RAM.
static fmrb_semaphore_t s_lock;
static fmrb_semaphore_t s_answered;
FMRB_EXT_RAM_BSS_ATTR static sc_box_t s_box;
FMRB_EXT_RAM_BSS_ATTR static char s_face[16];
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

static esp_err_t post_handler(httpd_req_t *req)
{
    const route_t *route = req->user_ctx;
    if (!authorized(req)) return refuse(req, 401, "unauthorized");
    if (httpd_req_get_hdr_value_len(req, "Transfer-Encoding") > 0) {
        refuse(req, 411, "a Content-Length is needed");
        return ESP_FAIL;
    }
    if (req->content_len > route->max_body) return refuse(req, 413, "the body is too large");

    size_t got = 0;
    int quiet = 0;
    while (got < req->content_len) {
        const int n = httpd_req_recv(req, s_in + got, req->content_len - got);
        if (n == HTTPD_SOCK_ERR_TIMEOUT && ++quiet < 2) continue;
        if (n <= 0) {
            if (n == HTTPD_SOCK_ERR_TIMEOUT) refuse(req, 408, "the body did not arrive");
            return ESP_FAIL;
        }
        got += (size_t)n;
    }

    if (stackchan_watch_app_id() < 0) return refuse(req, 503, "the app is not running");
    fmrb_semaphore_take(s_answered, 0);   // an answer that came as the last wait ended
    lock();
    const uint32_t id = sc_box_ask(&s_box, route->path, s_in, got);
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
    FMRB_LOGI(TAG, "%s: %d in %" PRIu32 " ms", route->path, status, (uint32_t)fmrb_hal_time_get_ms() - t0);
    return send_json(req, status, s_out);
}

/* ---- the servos: a person's commands, no app needed to stop ---- */

// This unit's centers. No file, no number, no default: then nothing moves.
static bool read_centers(sc_centers_t *c)
{
    static const char *const names[SC_AXES] = { "yaw_center", "pitch_center" };
    char err[64];
    bool found = false;
    toml_table_t *root = fmrb_toml_load_file_found(OWN_PATH, err, sizeof(err), &found);
    if (!root) return false;
    const toml_table_t *t = toml_table_in(root, "servo");
    bool ok = t != NULL;
    for (int a = 0; a < SC_AXES && ok; a++) {
        const toml_datum_t d = toml_int_in(t, names[a]);
        ok = d.ok && d.u.i >= 0 && d.u.i <= 1023;
        if (ok) c->tick[a] = (int)d.u.i;
    }
    toml_free(root);
    return ok && sc_centers_ok(c);
}

static esp_err_t servo_json(httpd_req_t *req)
{
    char body[SC_ANSWER_CAP];
    stackchan_head_json(body, sizeof(body));
    return send_json(req, 200, body);
}

static esp_err_t servo_arm(httpd_req_t *req)
{
    if (!authorized(req)) return refuse(req, 401, "unauthorized");
    sc_centers_t c;
    if (!read_centers(&c)) return refuse(req, 503, "no servo centers in " OWN_PATH);
    char query[32], dps[8];
    float cap = SC_DPS_MIN;
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK &&
        httpd_query_key_value(query, "dps", dps, sizeof(dps)) == ESP_OK) {
        cap = (float)atoi(dps);
    }
    const char *why = stackchan_head_arm(&c, cap);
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

int stackchan_api_route_count(void) { return ROUTE_COUNT + SERVO_URI_COUNT; }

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
              set ? "set" : "missing: every POST is refused (" SECRETS_PATH ", [stackchan] token)");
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
    char battery[8] = "null", rssi[8] = "null", face[20] = "null";
    const int pct = battery_percent();
    if (pct >= 0) snprintf(battery, sizeof(battery), "%d", pct);
    wifi_ap_record_t ap;
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) snprintf(rssi, sizeof(rssi), "%d", ap.rssi);
    if (stackchan_watch_app_id() >= 0) {
        lock();
        if (s_face[0]) snprintf(face, sizeof(face), "\"%s\"", s_face);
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
                           "\"face\":%s,",
                           fmrb_hal_time_get_ms(), rssi, battery, yaw, pitch, face);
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
    if (!s_lock || !s_answered) return FMRB_ERR_NO_MEMORY;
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

bool stackchan_api_set_face(const char *name)
{
    size_t n = 0;
    for (; name[n]; n++) {
        const char c = name[n];
        if (n >= sizeof(s_face) - 1 || !((c >= 'a' && c <= 'z') || c == '_')) return false;
    }
    if (!is_serving()) return true;
    lock();
    memcpy(s_face, name, n + 1);
    unlock();
    return true;
}
