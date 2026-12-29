// The C6's firmware rewritten over SDIO from a file on this board, when the
// user says so on the screen, or by hand over HTTP (doc/c6_update).
//
// begin, write and end are called one by one here rather than through
// esp_hosted 1.4.0's rpc_ota(), which erases the C6's spare slot before it
// opens the file and pads the last chunk with old bytes. The file is checked
// (c6_image.c, its SHA-256) before anything is sent, and hashed again as it is
// sent, a chunk at a time; on any failure "end" is not called, so the C6 keeps
// booting what it has.
//
// The work runs where the RPCs to the C6 run (wifi_run_on_manager), asked for
// from a task of its own, so that it needs no WiFi: with a C6 that does not
// fit, the station and its manager never start.
#include "c6_update.h"
#include "c6_file.h"
#include "c6_image.h"
#include "c6_link.h"
#include "wifi_task.h"
#include "fmrb_platform_sys.h"
#include "fmrb_rtos.h"
#include "fmrb_task_config.h"
#include "fmrb_hal_file.h"
#include "fmrb_hal_time.h"
#include "fmrb_log.h"
#include "fmrb_mem.h"
#include "esp_attr.h"
#include "esp_hosted.h"
#include "mbedtls/sha256.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#if defined(ESP_HOSTED_VERSION_MAJOR_1) && ESP_HOSTED_VERSION_MAJOR_1 >= 2
#include "esp_hosted_ota.h"
#define OTA_BEGIN()        esp_hosted_slave_ota_begin()
#define OTA_WRITE(p, n)    esp_hosted_slave_ota_write((p), (n))
#define OTA_END()          esp_hosted_slave_ota_end()
#define OTA_ACTIVATE()     esp_hosted_slave_ota_activate()
#else
// esp_hosted 1.4.0 keeps these in rpc_wrap.h, off the include path.
extern int rpc_ota_begin(void);
extern int rpc_ota_write(uint8_t *ota_data, uint32_t ota_data_len);
extern int rpc_ota_end(void);
#define OTA_BEGIN()        rpc_ota_begin()
#define OTA_WRITE(p, n)    rpc_ota_write((p), (n))
#define OTA_END()          rpc_ota_end()
#define OTA_ACTIVATE()     0
#endif

static const char *TAG = "c6_update";

#define C6_CHUNK 1400   /* what esp_hosted's own update sends */

typedef struct {
    char path[128];         /* "": the file c6_file.h finds, of this version */
    char version[33];
    uint32_t size;
    char sha256[65];        /* by path only: of the whole file */
    bool force;
    uint8_t chunk[C6_CHUNK];
} c6_update_t;

EXT_RAM_BSS_ATTR static c6_update_t *volatile s_req;   /* set while a request waits or runs */
// Written by the task that has the request, read by anyone: plain values.
EXT_RAM_BSS_ATTR static volatile c6_update_state_t s_state;
EXT_RAM_BSS_ATTR static volatile uint32_t s_sent, s_total;
EXT_RAM_BSS_ATTR static volatile c6_update_why_t s_code;
EXT_RAM_BSS_ATTR static const char *volatile s_why;
EXT_RAM_BSS_ATTR static volatile bool s_unsure;
EXT_RAM_BSS_ATTR static c6_image_t s_image;
// What this boot has to settle (c6_update_boot).
EXT_RAM_BSS_ATTR static char s_mark[33];            /* the version sent before this boot */
EXT_RAM_BSS_ATTR static volatile bool s_boot_begun, s_mark_read, s_told, s_settled, s_wifi_up;

// ---- How it is getting on --------------------------------------------------

void c6_update_status(c6_update_status_t *out)
{
    out->state = s_state;
    out->sent = s_sent;
    out->total = s_total;
    out->code = s_code;
    out->why = s_why ? s_why : "";
    out->kept = !s_unsure;
    memcpy(out->to, s_image.version, sizeof(out->to));
}

void c6_update_status_line(char *buf, size_t cap)
{
    static const char *const names[] = {
        "idle", "checking", "sending", "restarting", "refused", "failed" };
    c6_update_status_t st;
    c6_update_status(&st);
    unsigned percent = st.total ? (unsigned)(st.sent * 100ull / st.total) : 0;
    snprintf(buf, cap, "%s %u %d",
             st.state == C6_UPDATE_FAILED && !st.kept ? "unsure" : names[st.state],
             percent, (int)st.code);
}

bool c6_update_is_busy(void)
{
    return s_req != NULL;
}

static bool stop(c6_update_state_t state, c6_update_why_t code, const char *why)
{
    FMRB_LOGE(TAG, "%s: %s", state == C6_UPDATE_REFUSED ? "nothing sent" : "stopped", why);
    s_why = why;
    s_code = code;
    s_state = state;
    return false;
}

// ---- The file ----------------------------------------------------------------

static bool path_allowed(const char *path)
{
    static const char *const roots[] = { "/usr/share/", "/tmp/", "/mnt/sd/" };
    if (strstr(path, "..")) return false;
    for (size_t i = 0; i < sizeof(roots) / sizeof(roots[0]); i++) {
        if (strncmp(path, roots[i], strlen(roots[i])) == 0) return true;
    }
    return false;
}

typedef struct {
    bool force;
    uint32_t size;          /* of the file looked at last */
} look_t;

// c6_file_look_t: the first bytes and the size, not the whole file.
static c6_image_verdict_t look(const char *path, c6_image_t *img, void *arg)
{
    look_t *l = arg;
    fmrb_file_t f;
    memset(img, 0, sizeof(*img));
    l->size = 0;
    if (fmrb_hal_file_open(path, FMRB_O_RDONLY, &f) != FMRB_OK) return C6_IMAGE_MISSING;
    uint8_t head[C6_IMAGE_HEAD];
    size_t n = 0;
    bool ok = fmrb_hal_file_size(f, &l->size) == FMRB_OK &&
              fmrb_hal_file_read(f, head, sizeof(head), &n) == FMRB_OK;
    fmrb_hal_file_close(f);
    if (!ok) return C6_IMAGE_NOT_APP;
    char running[16];
    c6_link_version(running, sizeof(running));
    return c6_image_judge(head, n, l->size, (uint32_t)c6_link_line(), running, l->force, img);
}

void c6_update_file(char *buf, size_t cap)
{
    if (cap == 0) return;
    buf[0] = '\0';
    int st = c6_link_state();
    if (s_req || (st != C6_STATE_OK && st != C6_STATE_OLD && st != C6_STATE_NEW)) return;
    look_t l = { 0 };
    c6_image_t img;
    if (c6_file_find(look, &l, &img) >= 0) snprintf(buf, cap, "%s", img.version);
}

typedef enum { PASS_OK = 0, PASS_UNREADABLE, PASS_BROKEN, PASS_CUT_OFF } pass_t;

// Read the whole file, hashing it, and hand each chunk to the C6 when send is
// set. The SHA-256 the image ends with has to agree, and so has the one asked
// for when there is one.
static pass_t pass(c6_update_t *r, bool send)
{
    fmrb_file_t f;
    if (fmrb_hal_file_open(r->path, FMRB_O_RDONLY, &f) != FMRB_OK) return PASS_UNREADABLE;
    mbedtls_sha256_context sha, body;
    mbedtls_sha256_init(&sha);
    mbedtls_sha256_init(&body);
    c6_image_tail_t tail;
    c6_image_tail_init(&tail, r->size);
    uint8_t own[32] = { 0 }, whole[32] = { 0 };
    bool split = false;
    bool hashed = mbedtls_sha256_starts(&sha, 0) == 0;
    pass_t ret = PASS_OK;
    uint32_t total = 0, shown = 0;
    while (hashed) {
        size_t n = 0;
        if (fmrb_hal_file_read(f, r->chunk, C6_CHUNK, &n) != FMRB_OK) {
            ret = PASS_UNREADABLE;
            break;
        }
        if (n == 0) break;
        size_t covered = c6_image_tail_feed(&tail, r->chunk, n);
        hashed = mbedtls_sha256_update(&sha, r->chunk, covered) == 0;
        if (hashed && covered < n) {
            if (!split) {
                split = true;
                mbedtls_sha256_clone(&body, &sha);
                hashed = mbedtls_sha256_finish(&body, own) == 0;
            }
            hashed = hashed && mbedtls_sha256_update(&sha, r->chunk + covered, n - covered) == 0;
        }
        if (!hashed) break;
        if (send) {
            int rc = OTA_WRITE(r->chunk, (uint32_t)n);
            if (rc != 0) {
                FMRB_LOGE(TAG, "write failed at %u: %d", (unsigned)total, rc);
                ret = PASS_CUT_OFF;
                break;
            }
        }
        total += (uint32_t)n;
        if (send) s_sent = total;
        if (send && total - shown >= 128 * 1024) {
            shown = total;
            FMRB_LOGI(TAG, "sent %u of %u", (unsigned)total, (unsigned)r->size);
        }
    }
    fmrb_hal_file_close(f);
    if (hashed) hashed = mbedtls_sha256_finish(&sha, whole) == 0;
    mbedtls_sha256_free(&sha);
    mbedtls_sha256_free(&body);
    if (ret != PASS_OK) return ret;
    if (!hashed || !c6_image_tail_ok(&tail, own)) return PASS_BROKEN;
    if (r->sha256[0]) {
        static const char digits[] = "0123456789abcdef";
        char hex[65];
        for (int i = 0; i < 32; i++) {
            hex[i * 2] = digits[whole[i] >> 4];
            hex[i * 2 + 1] = digits[whole[i] & 15];
        }
        hex[64] = '\0';
        if (strcasecmp(hex, r->sha256) != 0) return PASS_BROKEN;
    }
    return PASS_OK;
}

static c6_update_why_t why_of(pass_t p)
{
    return p == PASS_UNREADABLE ? C6_WHY_UNREADABLE
         : p == PASS_CUT_OFF    ? C6_WHY_CUT_OFF : C6_WHY_BROKEN;
}

static const char *text_of(pass_t p)
{
    return p == PASS_UNREADABLE ? "the file cannot be read"
         : p == PASS_CUT_OFF    ? "the C6 did not take a part"
                                : "the SHA-256 does not agree";
}

// The file named in the request, checked whole.
static bool check_named(c6_update_t *r)
{
    look_t l = { .force = r->force };
    c6_image_verdict_t v = look(r->path, &s_image, &l);
    if (v == C6_IMAGE_MISSING) return stop(C6_UPDATE_REFUSED, C6_WHY_NO_FILE, c6_image_reason(v));
    if (l.size != r->size) return stop(C6_UPDATE_REFUSED, C6_WHY_BROKEN, "not the size asked for");
    if (v != C6_IMAGE_OK) return stop(C6_UPDATE_REFUSED, C6_WHY_NOT_FOR_C6, c6_image_reason(v));
    pass_t p = pass(r, false);
    return p == PASS_OK ? true : stop(C6_UPDATE_REFUSED, why_of(p), text_of(p));
}

// The first place whose file is of the version the user said yes to and is
// whole. The reason told is the first file's that is there and will not do.
static bool check_places(c6_update_t *r)
{
    c6_update_why_t code = C6_WHY_NO_FILE;
    const char *why = "no file of the version asked for";
    for (int i = 0; c6_file_path(i); i++) {
        look_t l = { 0 };
        c6_image_verdict_t v = look(c6_file_path(i), &s_image, &l);
        if (v == C6_IMAGE_MISSING || v == C6_IMAGE_SAME) continue;
        c6_update_why_t c = C6_WHY_NOT_FOR_C6;
        const char *w = c6_image_reason(v);
        if (v == C6_IMAGE_OK) {
            if (strcmp(s_image.version, r->version) != 0) continue;
            strcpy(r->path, c6_file_path(i));
            r->size = l.size;
            pass_t p = pass(r, false);
            if (p == PASS_OK) return true;
            c = why_of(p);
            w = text_of(p);
        }
        FMRB_LOGW(TAG, "%s: %s", c6_file_path(i), w);
        if (code == C6_WHY_NO_FILE) {
            code = c;
            why = w;
        }
    }
    return stop(C6_UPDATE_REFUSED, code, why);
}

// ---- What an update leaves for the next boot ---------------------------------

static void mark_write(const char *version)
{
    // esp-hosted 1.x: no desktop here reads it (c6_link.c, looked_for).
    if (c6_link_line() < 2) return;
    fmrb_file_info_t info;
    fmrb_file_t f;
    if (fmrb_hal_file_stat(C6_FILE_DIR, &info) != FMRB_OK) fmrb_hal_file_mkdir(C6_FILE_DIR);
    size_t len = strlen(version), n = 0;
    bool ok = fmrb_hal_file_open(C6_FILE_MARK, FMRB_O_WRONLY | FMRB_O_CREAT | FMRB_O_TRUNC, &f) == FMRB_OK;
    if (ok) {
        ok = fmrb_hal_file_write(f, version, len, &n) == FMRB_OK && n == len;
        ok = fmrb_hal_file_close(f) == FMRB_OK && ok;
    }
    if (!ok) FMRB_LOGW(TAG, "%s not written: the next boot will not say how it went", C6_FILE_MARK);
}

static void mark_read(void)
{
    fmrb_file_t f;
    if (fmrb_hal_file_open(C6_FILE_MARK, FMRB_O_RDONLY, &f) != FMRB_OK) return;
    size_t n = 0;
    if (fmrb_hal_file_read(f, s_mark, sizeof(s_mark) - 1, &n) != FMRB_OK) n = 0;
    fmrb_hal_file_close(f);
    s_mark[n] = '\0';
    s_mark[strcspn(s_mark, "\r\n")] = '\0';
    if (s_mark[0] == '\0') {
        fmrb_hal_file_remove(C6_FILE_MARK);
        return;
    }
    FMRB_LOGI(TAG, "an update to %s was sent before this boot", s_mark);
}

static void settle(void)
{
    if (s_settled) return;
    char running[16];
    c6_link_version(running, sizeof(running));
    c6_file_fate_t fate = c6_file_fate((c6_state_t)c6_link_state(), running, s_mark, s_wifi_up);
    if (fate == C6_FILE_LATER) return;
    s_settled = true;
    fmrb_file_info_t info;
    if (fate != C6_FILE_REMOVE || fmrb_hal_file_stat(C6_FILE_STORAGE, &info) != FMRB_OK) return;
    if (fmrb_hal_file_remove(C6_FILE_STORAGE) == FMRB_OK) {
        FMRB_LOGI(TAG, "removed %s (%u bytes): the C6 runs %s", C6_FILE_STORAGE,
                  (unsigned)info.size, running);
    } else {
        FMRB_LOGW(TAG, "%s could not be removed", C6_FILE_STORAGE);
    }
}

static void boot_task(void *arg)
{
    (void)arg;
    mark_read();
    s_mark_read = true;
    settle();
    fmrb_task_delete_ex(NULL);
}

void c6_update_boot(void)
{
    if (s_boot_begun) return;
    s_boot_begun = true;
    fmrb_task_handle_t task = NULL;
    if (fmrb_task_create_ex(boot_task, "c6_file", FMRB_WIFI_MGR_TASK_STACK_SIZE, NULL,
                            FMRB_WIFI_MGR_TASK_PRIORITY, &task,
                            FMRB_WIFI_MGR_TASK_FLAGS) != FMRB_PASS) {
        FMRB_LOGW(TAG, "no task to look at %s", C6_FILE_DIR);
    }
}

void c6_update_wifi_up(void)
{
    s_wifi_up = true;
    if (s_mark_read) settle();
}

void c6_update_done(char *buf, size_t cap)
{
    if (cap == 0) return;
    buf[0] = '\0';
    if (!s_mark_read || s_told || s_mark[0] == '\0' || c6_link_state() == C6_STATE_UNKNOWN) return;
    s_told = true;
    fmrb_hal_file_remove(C6_FILE_MARK);
    snprintf(buf, cap, "%s", s_mark);
}

// ---- The update --------------------------------------------------------------

// Whether the C6 waits to be told to boot what it was sent: from esp-hosted
// 2.6. An older one restarts by itself after "end".
static bool wants_activate(void)
{
#if defined(ESP_HOSTED_VERSION_MAJOR_1) && ESP_HOSTED_VERSION_MAJOR_1 >= 2
    char running[16];
    uint32_t v[3];
    c6_link_version(running, sizeof(running));
    return c6_image_version(running, v) && (v[0] > 2 || (v[0] == 2 && v[1] >= 6));
#else
    return false;
#endif
}

static bool update(c6_update_t *r)
{
    if (!(r->path[0] ? check_named(r) : check_places(r))) return false;
    char running[16];
    c6_link_version(running, sizeof(running));
    FMRB_LOGW(TAG, "%s: esp-hosted %s for the C6, which runs %s, %u bytes, checked: begin",
              r->path, s_image.version, running[0] ? running : "an unknown version",
              (unsigned)r->size);
    s_total = r->size;
    s_state = C6_UPDATE_SENDING;
    uint64_t t0 = fmrb_hal_time_get_us();
    int rc = OTA_BEGIN();
    if (rc != 0) {
        FMRB_LOGE(TAG, "begin: %d", rc);
        return stop(C6_UPDATE_FAILED, C6_WHY_NOT_BEGUN, "the C6 refused the update");
    }
    FMRB_LOGI(TAG, "begin took %u ms", (unsigned)((fmrb_hal_time_get_us() - t0) / 1000));
    pass_t p = pass(r, true);
    if (p != PASS_OK) return stop(C6_UPDATE_FAILED, why_of(p), text_of(p));
    // The last call decides what the C6 boots. When it fails, the C6 may have
    // done it all the same (its answer lost): the next boot tells.
    bool activate = wants_activate();
    if (!activate) mark_write(s_image.version);
    rc = OTA_END();
    if (rc != 0) {
        FMRB_LOGE(TAG, "end: %d", rc);
        s_unsure = !activate;
        return stop(C6_UPDATE_FAILED, C6_WHY_NOT_ACCEPTED, "the C6 did not accept what was sent");
    }
    if (activate) {
        mark_write(s_image.version);
        rc = OTA_ACTIVATE();
        if (rc != 0) {
            FMRB_LOGE(TAG, "activate: %d", rc);
            s_unsure = true;
            return stop(C6_UPDATE_FAILED, C6_WHY_NOT_SWITCHED, "the C6 did not switch to what was sent");
        }
    }
    FMRB_LOGW(TAG, "C6 updated to %s in %u ms; restarting", s_image.version,
              (unsigned)((fmrb_hal_time_get_us() - t0) / 1000));
    return true;
}

// Where the RPCs to the C6 run.
static void run(void *arg)
{
    if (!update(arg)) return;
    s_state = C6_UPDATE_RESTARTING;
    // The C6 restarts about now and the link does not outlive that. The
    // wait lets the last answer to whoever watches go out.
    fmrb_task_delay_ms(1000);
    fmrb_platform_sys_power(FMRB_SYS_POWER_RESET);
}

static void update_task(void *arg)
{
    wifi_run_on_manager(run, arg);
    s_req = NULL;
    fmrb_sys_free(arg);
    fmrb_task_delete_ex(NULL);
}

// A request to fill in; launch() takes it over.
static fmrb_err_t request_new(c6_update_t **out)
{
    if (s_req) {
        FMRB_LOGE(TAG, "an update is already under way");
        return FMRB_ERR_BUSY;
    }
    *out = fmrb_sys_malloc(sizeof(**out));
    if (!*out) return FMRB_ERR_NO_MEMORY;
    memset(*out, 0, offsetof(c6_update_t, chunk));
    return FMRB_OK;
}

static fmrb_err_t launch(c6_update_t *r)
{
    memset(&s_image, 0, sizeof(s_image));
    s_sent = 0;
    s_total = r->size;
    s_why = NULL;
    s_code = C6_WHY_NONE;
    s_unsure = false;
    s_state = C6_UPDATE_CHECKING;
    s_req = r;
    // The Wi-Fi manager's size: when that task runs, the work is on its stack.
    fmrb_task_handle_t task = NULL;
    if (fmrb_task_create_ex(update_task, "c6_update", FMRB_WIFI_MGR_TASK_STACK_SIZE, r,
                            FMRB_WIFI_MGR_TASK_PRIORITY, &task,
                            FMRB_WIFI_MGR_TASK_FLAGS) != FMRB_PASS) {
        s_req = NULL;
        fmrb_sys_free(r);
        stop(C6_UPDATE_REFUSED, C6_WHY_NO_MEMORY, "no memory for the task");
        return FMRB_ERR_NO_MEMORY;
    }
    return FMRB_OK;
}

fmrb_err_t c6_update_request(const char *path, uint32_t size, const char *sha256, bool force)
{
    c6_update_t *r;
    if (!path || !path[0] || !sha256 || size == 0 || strlen(sha256) != sizeof(r->sha256) - 1 ||
        strlen(path) >= sizeof(r->path) || !path_allowed(path)) {
        FMRB_LOGE(TAG, "bad request");
        return FMRB_ERR_INVALID_PARAM;
    }
    fmrb_err_t err = request_new(&r);
    if (err != FMRB_OK) return err;
    strcpy(r->path, path);
    strcpy(r->sha256, sha256);
    r->size = size;
    r->force = force;
    return launch(r);
}

fmrb_err_t c6_update_start(const char *version)
{
    c6_update_t *r;
    if (!version || !version[0] || strlen(version) >= sizeof(r->version)) {
        return FMRB_ERR_INVALID_PARAM;
    }
    fmrb_err_t err = request_new(&r);
    if (err != FMRB_OK) return err;
    strcpy(r->version, version);
    return launch(r);
}
