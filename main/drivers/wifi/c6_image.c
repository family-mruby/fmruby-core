#include "c6_image.h"

#include <string.h>

// esp_image_header_t (24 bytes), the first segment's header (8), then
// esp_app_desc_t: the layout is fixed by the bootloader.
#define IMAGE_MAGIC    0xE9
#define CHIP_OFFSET    12
#define CHIP_ESP32C6   13
#define SEAL_OFFSET    23                   /* hash_appended */
#define DESC_OFFSET    32
#define DESC_MAGIC     0xABCD5432u
#define DESC_VERSION   (DESC_OFFSET + 16)   /* char[32] */
#define DESC_PROJECT   (DESC_OFFSET + 48)   /* char[32] */
#define HOSTED_PROJECT "network_adapter"    /* esp-hosted's slave app */

static uint32_t le32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

// By hand, not sscanf: the desktop's task asks too, and newlib's takes about
// 1 KB of stack.
bool c6_image_version(const char *text, uint32_t v[3])
{
    v[0] = v[1] = v[2] = 0;
    for (int i = 0; i < 3; i++) {
        if (*text < '0' || *text > '9') return false;
        while (*text >= '0' && *text <= '9') v[i] = v[i] * 10 + (uint32_t)(*text++ - '0');
        if (i < 2 && *text++ != '.') return false;
    }
    return true;
}

c6_image_verdict_t c6_image_judge(const uint8_t *head, size_t n, uint32_t size,
                                  uint32_t host_major, const char *running, bool force,
                                  c6_image_t *out)
{
    memset(out, 0, sizeof(*out));
    if (n < C6_IMAGE_HEAD || head[0] != IMAGE_MAGIC) return C6_IMAGE_NOT_APP;
    if ((head[CHIP_OFFSET] | head[CHIP_OFFSET + 1] << 8) != CHIP_ESP32C6) {
        return C6_IMAGE_OTHER_CHIP;
    }
    if (le32(head + DESC_OFFSET) != DESC_MAGIC) return C6_IMAGE_NOT_APP;
    if (strncmp((const char *)head + DESC_PROJECT, HOSTED_PROJECT, 32) != 0) {
        return C6_IMAGE_OTHER_APP;
    }
    if (size < C6_IMAGE_MIN_SIZE || size > C6_IMAGE_MAX_SIZE) return C6_IMAGE_BAD_SIZE;

    memcpy(out->version, head + DESC_VERSION, 32);
    uint32_t v[3], now[3];
    bool numbered = c6_image_version(out->version, v);
    out->major = v[0];
    out->minor = v[1];
    out->patch = v[2];
    if (head[SEAL_OFFSET] != 1) return C6_IMAGE_NO_SEAL;
    if (force) return C6_IMAGE_OK;
    if (!numbered || v[0] != host_major) return C6_IMAGE_OTHER_LINE;
    bool same = c6_image_version(running, now) && memcmp(v, now, sizeof(v)) == 0;
    return same ? C6_IMAGE_SAME : C6_IMAGE_OK;
}

void c6_image_tail_init(c6_image_tail_t *t, uint32_t size)
{
    memset(t, 0, sizeof(*t));
    t->size = size;
}

size_t c6_image_tail_feed(c6_image_tail_t *t, const uint8_t *p, size_t n)
{
    uint32_t covered = t->size > C6_IMAGE_SEAL ? t->size - C6_IMAGE_SEAL : 0;
    size_t hashed = 0;
    if (t->at < covered) {
        hashed = covered - t->at;
        if (hashed > n) hashed = n;
    }
    for (size_t i = hashed; i < n; i++) {
        uint32_t k = t->at + (uint32_t)i - covered;
        if (k < C6_IMAGE_SEAL) t->seal[k] = p[i];
    }
    t->at += (uint32_t)n;
    return hashed;
}

bool c6_image_tail_ok(const c6_image_tail_t *t, const uint8_t sha256[C6_IMAGE_SEAL])
{
    return t->size > C6_IMAGE_SEAL && t->at == t->size &&
           memcmp(t->seal, sha256, C6_IMAGE_SEAL) == 0;
}

const char *c6_image_reason(c6_image_verdict_t verdict)
{
    switch (verdict) {
    case C6_IMAGE_OK:         return "";
    case C6_IMAGE_BAD_SIZE:   return "the size is not a C6 firmware's";
    case C6_IMAGE_NOT_APP:    return "not a firmware image";
    case C6_IMAGE_OTHER_CHIP: return "a firmware for another chip";
    case C6_IMAGE_OTHER_APP:  return "not the esp-hosted firmware";
    case C6_IMAGE_OTHER_LINE: return "a version that does not fit this firmware";
    case C6_IMAGE_SAME:       return "the C6 runs this version already";
    case C6_IMAGE_NO_SEAL:    return "the image does not end with its SHA-256";
    case C6_IMAGE_MISSING:    return "no such file";
    }
    return "?";
}
