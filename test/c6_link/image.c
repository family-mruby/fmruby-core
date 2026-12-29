// Host tests for what the C6 beside a P4 may be given
// (main/drivers/wifi/c6_image.c, doc/c6_update).

#include "c6_image.h"

#include <stdio.h>
#include <string.h>

static int g_fail = 0;
static int g_count = 0;

#define SIZE 1240368u

static void image(uint8_t *h, int chip, const char *project, const char *version)
{
    static const uint8_t magic[4] = { 0x32, 0x54, 0xCD, 0xAB };
    memset(h, 0, C6_IMAGE_HEAD);
    h[0] = 0xE9;
    h[12] = (uint8_t)chip;
    memcpy(h + 32, magic, 4);
    strcpy((char *)h + 48, version);
    strcpy((char *)h + 80, project);
}

static void check(const char *what, const uint8_t *h, size_t n, uint32_t size, uint32_t line,
                  const char *running, bool force, c6_image_verdict_t want)
{
    c6_image_t img;
    c6_image_verdict_t got = c6_image_judge(h, n, size, line, running, force, &img);
    g_count++;
    if (got != want || (got == C6_IMAGE_OK) != (c6_image_reason(got)[0] == '\0')) {
        printf("FAIL %s: %d \"%s\" (want %d)\n", what, got, c6_image_reason(got), want);
        g_fail++;
    }
}

int main(void)
{
    uint8_t h[C6_IMAGE_HEAD];
    const size_t n = sizeof(h);

    image(h, 13, "network_adapter", "2.12.13");
    check("newer", h, n, SIZE, 2, "2.12.1", false, C6_IMAGE_OK);
    check("the C6 gives no version", h, n, SIZE, 2, "", false, C6_IMAGE_OK);
    check("the same", h, n, SIZE, 2, "2.12.13", false, C6_IMAGE_SAME);
    check("the same, forced", h, n, SIZE, 2, "2.12.13", true, C6_IMAGE_OK);
    check("another line", h, n, SIZE, 1, "1.4.1", false, C6_IMAGE_OTHER_LINE);
    check("another line, forced", h, n, SIZE, 1, "1.4.1", true, C6_IMAGE_OK);
    check("too big", h, n, C6_IMAGE_MAX_SIZE + 1, 2, "2.12.1", true, C6_IMAGE_BAD_SIZE);
    check("too small", h, n, 4096, 2, "2.12.1", true, C6_IMAGE_BAD_SIZE);
    check("cut short", h, 100, 100, 2, "2.12.1", true, C6_IMAGE_NOT_APP);
    c6_image_t img;
    c6_image_judge(h, n, SIZE, 2, "", false, &img);
    g_count++;
    if (img.major != 2 || img.minor != 12 || img.patch != 13 || strcmp(img.version, "2.12.13")) {
        printf("FAIL version: %s\n", img.version);
        g_fail++;
    }

    image(h, 13, "network_adapter", "v2-custom");
    check("no version", h, n, SIZE, 2, "2.12.1", false, C6_IMAGE_OTHER_LINE);
    image(h, 18, "network_adapter", "2.12.13");
    check("for the P4", h, n, SIZE, 2, "2.12.1", true, C6_IMAGE_OTHER_CHIP);
    image(h, 13, "hello_world", "2.12.13");
    check("another app", h, n, SIZE, 2, "2.12.1", true, C6_IMAGE_OTHER_APP);
    image(h, 13, "network_adapter", "2.12.13");
    h[0] = 'P';
    check("not an image", h, n, SIZE, 2, "2.12.1", true, C6_IMAGE_NOT_APP);
    h[0] = 0xE9;
    h[32] = 0;
    check("no description", h, n, SIZE, 2, "2.12.1", true, C6_IMAGE_NOT_APP);

    printf("c6_image: %d checks, %d failed\n", g_count, g_fail);
    return g_fail ? 1 : 0;
}
