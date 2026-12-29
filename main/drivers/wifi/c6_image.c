#include "c6_image.h"

#include <stdio.h>
#include <string.h>

// esp_image_header_t (24 bytes), the first segment's header (8), then
// esp_app_desc_t: the layout is fixed by the bootloader.
#define IMAGE_MAGIC    0xE9
#define CHIP_OFFSET    12
#define CHIP_ESP32C6   13
#define DESC_OFFSET    32
#define DESC_MAGIC     0xABCD5432u
#define DESC_VERSION   (DESC_OFFSET + 16)   /* char[32] */
#define DESC_PROJECT   (DESC_OFFSET + 48)   /* char[32] */
#define HOSTED_PROJECT "network_adapter"    /* esp-hosted's slave app */

static uint32_t le32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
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
    unsigned major = 0, minor = 0, patch = 0;
    int got = sscanf(out->version, "%u.%u.%u", &major, &minor, &patch);
    out->major = major;
    out->minor = minor;
    out->patch = patch;
    if (force) return C6_IMAGE_OK;
    if (got != 3 || major != host_major) return C6_IMAGE_OTHER_LINE;
    char same[33];
    snprintf(same, sizeof(same), "%u.%u.%u", major, minor, patch);
    return strcmp(same, running) == 0 ? C6_IMAGE_SAME : C6_IMAGE_OK;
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
    }
    return "?";
}
