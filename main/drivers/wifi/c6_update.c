// The C6's firmware rewritten over SDIO from a file on this board, started by
// hand (doc/c6_update).
//
// begin, write and end are called one by one here rather than through
// esp_hosted 1.4.0's rpc_ota(), which erases the C6's spare slot before it
// opens the file and pads the last chunk with old bytes. The file is checked
// (c6_image.c, size, SHA-256) before anything is sent, and hashed again as it
// is sent, a chunk at a time;
// on any failure "end" is not called, so the C6 keeps booting what it has.
#include "c6_update.h"
#include "c6_image.h"
#include "c6_link.h"
#include "wifi_task.h"
#include "fmrb_platform_sys.h"
#include "fmrb_rtos.h"
#include "fmrb_hal_file.h"
#include "fmrb_hal_time.h"
#include "fmrb_log.h"
#include "fmrb_mem.h"
#include "esp_attr.h"
#include "esp_hosted.h"
#include "mbedtls/sha256.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#if defined(ESP_HOSTED_VERSION_MAJOR_1) && ESP_HOSTED_VERSION_MAJOR_1 >= 2
#include "esp_hosted_ota.h"
#define OTA_BEGIN()        esp_hosted_slave_ota_begin()
#define OTA_WRITE(p, n)    esp_hosted_slave_ota_write((p), (n))
#define OTA_END()          esp_hosted_slave_ota_end()
#else
// esp_hosted 1.4.0 keeps these in rpc_wrap.h, off the include path.
extern int rpc_ota_begin(void);
extern int rpc_ota_write(uint8_t *ota_data, uint32_t ota_data_len);
extern int rpc_ota_end(void);
#define OTA_BEGIN()        rpc_ota_begin()
#define OTA_WRITE(p, n)    rpc_ota_write((p), (n))
#define OTA_END()          rpc_ota_end()
#endif

static const char *TAG = "c6_update";

#define C6_CHUNK 1400   /* what esp_hosted's own update sends */

typedef struct {
    char path[128];
    uint32_t size;
    char sha256[65];
    bool force;
    uint8_t chunk[C6_CHUNK];
} c6_update_t;

static c6_update_t *volatile s_req;   /* set while a request waits or runs */
// Written by the task that has the request, read by anyone: plain values.
EXT_RAM_BSS_ATTR static volatile c6_update_state_t s_state;
EXT_RAM_BSS_ATTR static volatile uint32_t s_sent, s_total;
EXT_RAM_BSS_ATTR static const char *volatile s_why;
EXT_RAM_BSS_ATTR static c6_image_t s_image;

void c6_update_status(c6_update_status_t *out)
{
    out->state = s_state;
    out->sent = s_sent;
    out->total = s_total;
    out->why = s_why ? s_why : "";
    memcpy(out->to, s_image.version, sizeof(out->to));
}

bool c6_update_is_busy(void)
{
    return s_req != NULL;
}

static bool stop(c6_update_state_t state, const char *why)
{
    FMRB_LOGE(TAG, "%s: %s", state == C6_UPDATE_REFUSED ? "nothing sent" : "stopped", why);
    s_why = why;
    s_state = state;
    return false;
}

static bool path_allowed(const char *path)
{
    static const char *const roots[] = { "/usr/share/", "/tmp/", "/mnt/sd/" };
    if (strstr(path, "..")) return false;
    for (size_t i = 0; i < sizeof(roots) / sizeof(roots[0]); i++) {
        if (strncmp(path, roots[i], strlen(roots[i])) == 0) return true;
    }
    return false;
}

fmrb_err_t c6_update_request(const char *path, uint32_t size, const char *sha256, bool force)
{
    if (s_req) {
        FMRB_LOGE(TAG, "an update is already under way");
        return FMRB_ERR_BUSY;
    }
    if (!path || !sha256 || size == 0 || strlen(sha256) != 64 ||
        strlen(path) >= sizeof(s_req->path) || !path_allowed(path)) {
        FMRB_LOGE(TAG, "bad request");
        return FMRB_ERR_INVALID_PARAM;
    }
    c6_update_t *r = fmrb_sys_malloc(sizeof(*r));
    if (!r) return FMRB_ERR_NO_MEMORY;
    strcpy(r->path, path);
    strcpy(r->sha256, sha256);
    r->size = size;
    r->force = force;
    memset(&s_image, 0, sizeof(s_image));
    s_sent = 0;
    s_total = size;
    s_why = NULL;
    s_state = C6_UPDATE_CHECKING;
    s_req = r;
    fmrb_err_t err = wifi_request_c6_update();
    if (err != FMRB_OK) {
        FMRB_LOGE(TAG, "WiFi is not connected");
        s_state = C6_UPDATE_IDLE;
        s_req = NULL;
        fmrb_sys_free(r);
    }
    return err;
}

// The first bytes and the size, before the whole file is read.
static bool judge(c6_update_t *r)
{
    fmrb_file_t f;
    if (fmrb_hal_file_open(r->path, FMRB_O_RDONLY, &f) != FMRB_OK) {
        return stop(C6_UPDATE_REFUSED, "the file cannot be opened");
    }
    uint32_t size = 0;
    size_t n = 0;
    bool ok = fmrb_hal_file_size(f, &size) == FMRB_OK &&
              fmrb_hal_file_read(f, r->chunk, C6_IMAGE_HEAD, &n) == FMRB_OK;
    fmrb_hal_file_close(f);
    if (!ok) return stop(C6_UPDATE_REFUSED, "the file cannot be read");
    if (size != r->size) return stop(C6_UPDATE_REFUSED, "not the size asked for");
    char running[16];
    c6_link_version(running, sizeof(running));
    c6_image_verdict_t v = c6_image_judge(r->chunk, n, size, (uint32_t)c6_link_line(), running,
                                          r->force, &s_image);
    if (v != C6_IMAGE_OK) return stop(C6_UPDATE_REFUSED, c6_image_reason(v));
    FMRB_LOGI(TAG, "%s: esp-hosted %s for the C6, which runs %s", r->path, s_image.version,
              running[0] ? running : "an unknown version");
    return true;
}

// Read the whole file, hashing it, and hand each chunk to the C6 when send is
// set. NULL when all of it went and the size and the hash are the asked ones,
// or what went wrong.
static const char *pass(c6_update_t *r, bool send)
{
    fmrb_file_t f;
    if (fmrb_hal_file_open(r->path, FMRB_O_RDONLY, &f) != FMRB_OK) {
        return "the file cannot be opened";
    }
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    const char *why = mbedtls_sha256_starts(&sha, 0) == 0 ? NULL : "SHA-256 failed";
    uint32_t total = 0, shown = 0;
    while (!why) {
        size_t n = 0;
        if (fmrb_hal_file_read(f, r->chunk, C6_CHUNK, &n) != FMRB_OK) {
            why = "the file cannot be read";
            break;
        }
        if (n == 0) break;
        if (mbedtls_sha256_update(&sha, r->chunk, n) != 0) {
            why = "SHA-256 failed";
            break;
        }
        if (send) {
            int rc = OTA_WRITE(r->chunk, (uint32_t)n);
            if (rc != 0) {
                FMRB_LOGE(TAG, "write failed at %u: %d", (unsigned)total, rc);
                why = "the C6 did not take a part";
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
    uint8_t h[32];
    char hex[65] = "";
    if (!why && mbedtls_sha256_finish(&sha, h) == 0) {
        static const char digits[] = "0123456789abcdef";
        for (int i = 0; i < 32; i++) {
            hex[i * 2] = digits[h[i] >> 4];
            hex[i * 2 + 1] = digits[h[i] & 15];
        }
        hex[64] = '\0';
    }
    mbedtls_sha256_free(&sha);
    if (why) return why;
    if (total != r->size || strcasecmp(hex, r->sha256) != 0) {
        FMRB_LOGE(TAG, "%u bytes, sha256 %s", (unsigned)total, hex);
        return "the SHA-256 is not the one asked for";
    }
    return NULL;
}

// Whether the C6 waits to be told to boot what it was sent: from esp-hosted
// 2.6. An older one restarts by itself after "end".
static bool wants_activate(void)
{
#if defined(ESP_HOSTED_VERSION_MAJOR_1) && ESP_HOSTED_VERSION_MAJOR_1 >= 2
    char running[16];
    unsigned major = 0, minor = 0;
    c6_link_version(running, sizeof(running));
    return sscanf(running, "%u.%u", &major, &minor) == 2 &&
           (major > 2 || (major == 2 && minor >= 6));
#else
    return false;
#endif
}

static bool update(c6_update_t *r)
{
    if (!judge(r)) return false;
    const char *why = pass(r, false);
    if (why) return stop(C6_UPDATE_REFUSED, why);
    FMRB_LOGW(TAG, "file checked (%u bytes): begin", (unsigned)r->size);
    s_state = C6_UPDATE_SENDING;
    uint64_t t0 = fmrb_hal_time_get_us();
    int rc = OTA_BEGIN();
    if (rc != 0) {
        FMRB_LOGE(TAG, "begin: %d", rc);
        return stop(C6_UPDATE_FAILED, "the C6 refused the update");
    }
    FMRB_LOGI(TAG, "begin took %u ms", (unsigned)((fmrb_hal_time_get_us() - t0) / 1000));
    why = pass(r, true);
    if (why) return stop(C6_UPDATE_FAILED, why);
    rc = OTA_END();
    if (rc != 0) {
        FMRB_LOGE(TAG, "end: %d", rc);
        return stop(C6_UPDATE_FAILED, "the C6 did not accept what was sent");
    }
#if defined(ESP_HOSTED_VERSION_MAJOR_1) && ESP_HOSTED_VERSION_MAJOR_1 >= 2
    rc = wants_activate() ? esp_hosted_slave_ota_activate() : 0;
    if (rc != 0) {
        FMRB_LOGE(TAG, "activate: %d", rc);
        return stop(C6_UPDATE_FAILED, "the C6 did not switch to what was sent");
    }
#endif
    FMRB_LOGW(TAG, "C6 updated to %s in %u ms; restarting", s_image.version,
              (unsigned)((fmrb_hal_time_get_us() - t0) / 1000));
    return true;
}

void c6_update_run(void)
{
    c6_update_t *r = s_req;
    if (!r) return;
    if (update(r)) {
        s_state = C6_UPDATE_RESTARTING;
        // The C6 restarts about now and the link does not outlive that. The
        // wait lets the last answer to whoever watches go out.
        fmrb_task_delay_ms(1000);
        fmrb_platform_sys_power(FMRB_SYS_POWER_RESET);
    }
    s_req = NULL;
    fmrb_sys_free(r);
}
