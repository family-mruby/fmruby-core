// The C6's firmware rewritten over SDIO, started by hand (doc/wifi_latency).
//
// begin, write and end are called one by one here rather than through
// esp_hosted 1.4.0's rpc_ota(), which erases the C6's spare slot before it
// opens the file and pads the last chunk with old bytes. The file is checked
// (size, SHA-256) before anything is sent, and hashed again as it is sent;
// on any failure "end" is not called, so the C6 keeps booting what it has.
#include "c6_update.h"
#include "wifi_task.h"
#include "fmrb_hal_file.h"
#include "fmrb_hal_time.h"
#include "fmrb_log.h"
#include "fmrb_mem.h"
#include "esp_hosted.h"
#include "mbedtls/sha256.h"

#include <stdbool.h>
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
    uint8_t chunk[C6_CHUNK];
} c6_update_t;

static c6_update_t *s_req;   /* set while a request waits or runs */

fmrb_err_t c6_update_request(const char *path, uint32_t size, const char *sha256)
{
    if (s_req) {
        FMRB_LOGE(TAG, "an update is already under way");
        return FMRB_ERR_BUSY;
    }
    if (!path || !sha256 || size == 0 || strlen(sha256) != 64 ||
        strlen(path) >= sizeof(s_req->path)) {
        FMRB_LOGE(TAG, "bad request");
        return FMRB_ERR_INVALID_PARAM;
    }
    c6_update_t *r = fmrb_sys_malloc(sizeof(*r));
    if (!r) return FMRB_ERR_NO_MEMORY;
    strcpy(r->path, path);
    strcpy(r->sha256, sha256);
    r->size = size;
    s_req = r;
    fmrb_err_t err = wifi_request_c6_update();
    if (err != FMRB_OK) {
        FMRB_LOGE(TAG, "WiFi is not connected");
        s_req = NULL;
        fmrb_sys_free(r);
    }
    return err;
}

// Read the whole file, hashing it, and hand each chunk to the C6 when send is
// set. True when all of it went and the size and the hash are the asked ones.
static bool pass(c6_update_t *r, bool send)
{
    fmrb_file_t f;
    if (fmrb_hal_file_open(r->path, FMRB_O_RDONLY, &f) != FMRB_OK) {
        FMRB_LOGE(TAG, "cannot open %s", r->path);
        return false;
    }
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    bool ok = mbedtls_sha256_starts(&sha, 0) == 0;
    uint32_t total = 0, shown = 0;
    while (ok) {
        size_t n = 0;
        if (fmrb_hal_file_read(f, r->chunk, C6_CHUNK, &n) != FMRB_OK) {
            FMRB_LOGE(TAG, "read failed at %u", (unsigned)total);
            ok = false;
            break;
        }
        if (n == 0) break;
        ok = mbedtls_sha256_update(&sha, r->chunk, n) == 0;
        if (ok && send) {
            int rc = OTA_WRITE(r->chunk, (uint32_t)n);
            if (rc != 0) {
                FMRB_LOGE(TAG, "write failed at %u: %d", (unsigned)total, rc);
                ok = false;
            }
        }
        total += (uint32_t)n;
        if (send && total - shown >= 128 * 1024) {
            shown = total;
            FMRB_LOGI(TAG, "sent %u of %u", (unsigned)total, (unsigned)r->size);
        }
    }
    fmrb_hal_file_close(f);
    uint8_t h[32];
    char hex[65] = "";
    if (ok && mbedtls_sha256_finish(&sha, h) == 0) {
        static const char digits[] = "0123456789abcdef";
        for (int i = 0; i < 32; i++) {
            hex[i * 2] = digits[h[i] >> 4];
            hex[i * 2 + 1] = digits[h[i] & 15];
        }
        hex[64] = '\0';
    }
    mbedtls_sha256_free(&sha);
    if (!ok) return false;
    if (total != r->size || strcasecmp(hex, r->sha256) != 0) {
        FMRB_LOGE(TAG, "not the file asked for: %u bytes, sha256 %s", (unsigned)total, hex);
        return false;
    }
    return true;
}

static bool update(c6_update_t *r)
{
    if (!pass(r, false)) return false;
    FMRB_LOGW(TAG, "file checked (%u bytes): begin", (unsigned)r->size);
    uint64_t t0 = fmrb_hal_time_get_us();
    int rc = OTA_BEGIN();
    if (rc != 0) {
        FMRB_LOGE(TAG, "the C6 refused the update (begin: %d); it keeps its firmware", rc);
        return false;
    }
    FMRB_LOGI(TAG, "begin took %u ms", (unsigned)((fmrb_hal_time_get_us() - t0) / 1000));
    if (!pass(r, true)) return false;
    rc = OTA_END();
    if (rc != 0) {
        FMRB_LOGE(TAG, "end failed: %d", rc);
        return false;
    }
#if defined(ESP_HOSTED_VERSION_MAJOR_1) && ESP_HOSTED_VERSION_MAJOR_1 >= 2
    // A 2.x C6 boots the new image only when told to.
    rc = esp_hosted_slave_ota_activate();
    if (rc != 0) {
        FMRB_LOGE(TAG, "activate failed: %d", rc);
        return false;
    }
#endif
    FMRB_LOGW(TAG, "C6 updated in %u ms; it restarts now, flash the matching P4 firmware",
              (unsigned)((fmrb_hal_time_get_us() - t0) / 1000));
    return true;
}

void c6_update_run(void)
{
    c6_update_t *r = s_req;
    if (!r) return;
    if (!update(r)) FMRB_LOGE(TAG, "update stopped; the C6 boots what it had");
    s_req = NULL;
    fmrb_sys_free(r);
}
