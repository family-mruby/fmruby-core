// Host tests for what the C6 beside a P4 may be given, where it is looked for
// when it is removed, and how the C6 comes to boot it
// (main/drivers/wifi/c6_image.c, c6_file.c, c6_switch.c, doc/c6_update). With file names as arguments: whether each is whole.

#include "c6_file.h"
#include "c6_image.h"
#include "c6_switch.h"
#include "sha256.h"

#include <stdio.h>
#include <stdlib.h>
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
    h[23] = 1;                  /* hash_appended */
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

static void expect(const char *what, long got, long want)
{
    g_count++;
    if (got != want) {
        printf("FAIL %s: %ld (want %ld)\n", what, got, want);
        g_fail++;
    }
}

// Goes through the bytes in pieces of `step`, as c6_update.c reads a file.
static bool whole(const uint8_t *p, size_t n, size_t step)
{
    c6_image_tail_t t;
    c6_image_tail_init(&t, (uint32_t)n);
    uint8_t *covered = malloc(n + 1);
    size_t k = 0;
    for (size_t at = 0; at < n; at += step) {
        size_t len = n - at < step ? n - at : step;
        size_t h = c6_image_tail_feed(&t, p + at, len);
        memcpy(covered + k, p + at, h);
        k += h;
    }
    uint8_t sha[32];
    test_sha256(covered, k, sha);
    free(covered);
    return c6_image_tail_ok(&t, sha);
}

static void test_tail(void)
{
    enum { N = 5000 };
    static uint8_t b[N];
    for (int i = 0; i < N; i++) b[i] = (uint8_t)(i * 7 + i / 256);
    test_sha256(b, N - 32, b + N - 32);
    expect("whole, 1400 at a time", whole(b, N, 1400), 1);
    expect("whole, a byte at a time", whole(b, N, 1), 1);
    expect("whole, the SHA-256 in two pieces", whole(b, N, N - 16), 1);
    expect("whole, in one piece", whole(b, N, N), 1);
    expect("cut at the end", whole(b, N - 1, 1400), 0);
    expect("cut by the SHA-256", whole(b, N - 32, 1400), 0);
    b[N / 2] ^= 0x10;
    expect("one bit in the middle", whole(b, N, 1400), 0);
    b[N / 2] ^= 0x10;
    b[N - 1] ^= 0x01;
    expect("one bit of the SHA-256", whole(b, N, 1400), 0);
    expect("shorter than a SHA-256", whole(b, 20, 1400), 0);
}

static void test_version(void)
{
    uint32_t v[3];
    expect("2.12.13", c6_image_version("2.12.13", v) && v[0] == 2 && v[1] == 12 && v[2] == 13, 1);
    expect("2.12.13-rc", c6_image_version("2.12.13-rc", v) && v[2] == 13, 1);
    expect("2.12", c6_image_version("2.12", v), 0);
    expect("v2.12.1", c6_image_version("v2.12.1", v), 0);
    expect("empty", c6_image_version("", v), 0);
}

// The three places, as the verdicts of what lies there.
static c6_image_verdict_t look(const char *path, c6_image_t *img, void *arg)
{
    const c6_image_verdict_t *there = arg;
    (void)img;
    for (int i = 0; c6_file_path(i); i++) {
        if (strcmp(path, c6_file_path(i)) == 0) return there[i];
    }
    return C6_IMAGE_MISSING;
}

static void find(const char *what, c6_image_verdict_t a, c6_image_verdict_t b,
                 c6_image_verdict_t c, int want)
{
    c6_image_verdict_t there[3] = { a, b, c };
    c6_image_t img;
    expect(what, c6_file_find(look, there, &img), want);
}

static void test_file(void)
{
    expect("1st place", strcmp(c6_file_path(0), "/usr/share/c6/esp32c6-hosted.bin"), 0);
    expect("2nd place", strcmp(c6_file_path(1), "/mnt/sd/c6/esp32c6-hosted.bin"), 0);
    expect("3rd place", strcmp(c6_file_path(2), "/tmp/esp32c6-hosted.bin"), 0);
    expect("no 4th place", c6_file_path(3) == NULL, 1);
    const c6_image_verdict_t ok = C6_IMAGE_OK, no = C6_IMAGE_MISSING;
    find("nothing", no, no, no, -1);
    find("all three", ok, ok, ok, 0);
    find("on the card", no, ok, ok, 1);
    find("in /tmp", no, no, ok, 2);
    find("one that will not do is passed over", C6_IMAGE_NOT_APP, C6_IMAGE_NO_SEAL, ok, 2);
    find("what the C6 runs is passed over", C6_IMAGE_SAME, ok, no, 1);
    find("only what the C6 runs", C6_IMAGE_SAME, no, no, -1);
    find("another line", C6_IMAGE_OTHER_LINE, no, no, -1);

    expect("offered: fits", c6_file_wanted(C6_STATE_OK), 1);
    expect("offered: too old", c6_file_wanted(C6_STATE_OLD), 1);
    expect("offered: too new", c6_file_wanted(C6_STATE_NEW), 1);
    expect("offered: gives no version", c6_file_wanted(C6_STATE_SILENT), 1);
    expect("offered: suspect", c6_file_wanted(C6_STATE_SUSPECT), 1);
    expect("offered: no link", c6_file_wanted(C6_STATE_NO_LINK), 0);
    expect("offered: not looked at", c6_file_wanted(C6_STATE_UNKNOWN), 0);

    // An ordinary boot: WiFi says nothing about it
    for (int wifi = 0; wifi < 2; wifi++) {
        expect("fits", c6_file_fate(C6_STATE_OK, "2.12.13", "", wifi), C6_FILE_REMOVE);
        expect("too old", c6_file_fate(C6_STATE_OLD, "1.4.1", "", wifi), C6_FILE_KEEP);
        expect("too new", c6_file_fate(C6_STATE_NEW, "3.0.0", "", wifi), C6_FILE_KEEP);
        expect("not read", c6_file_fate(C6_STATE_SILENT, "", "", wifi), C6_FILE_KEEP);
        expect("suspect", c6_file_fate(C6_STATE_SUSPECT, "", "", wifi), C6_FILE_KEEP);
        expect("no link", c6_file_fate(C6_STATE_NO_LINK, "", "", wifi), C6_FILE_KEEP);
        expect("not looked at", c6_file_fate(C6_STATE_UNKNOWN, "", "", wifi), C6_FILE_KEEP);
    }
    // Right after an update
    expect("updated, no WiFi yet", c6_file_fate(C6_STATE_OK, "2.12.13", "2.12.13", false), C6_FILE_LATER);
    expect("updated, WiFi up", c6_file_fate(C6_STATE_OK, "2.12.13", "2.12.13", true), C6_FILE_REMOVE);
    expect("still the old one", c6_file_fate(C6_STATE_OK, "2.12.1", "2.12.13", true), C6_FILE_KEEP);
    expect("updated, not read", c6_file_fate(C6_STATE_SILENT, "", "2.12.13", true), C6_FILE_KEEP);
    expect("updated, another line", c6_file_fate(C6_STATE_OLD, "1.4.1", "2.12.13", true), C6_FILE_KEEP);
    expect("the mark is no version", c6_file_fate(C6_STATE_OK, "2.12.13", "junk", true), C6_FILE_KEEP);
}

static void test_switch(void)
{
    expect("1.4.1", c6_switch_of("1.4.1"), C6_SWITCH_AT_END);
    expect("2.5.12", c6_switch_of("2.5.12"), C6_SWITCH_AT_END);
    expect("2.6.0", c6_switch_of("2.6.0"), C6_SWITCH_WHEN_TOLD);
    expect("2.12.13", c6_switch_of("2.12.13"), C6_SWITCH_WHEN_TOLD);
    expect("3.0.0", c6_switch_of("3.0.0"), C6_SWITCH_WHEN_TOLD);
    expect("no version", c6_switch_of(""), C6_SWITCH_UNKNOWN);
    expect("0.0.6", c6_switch_of("0.0.6"), C6_SWITCH_UNKNOWN);

    // { how, "activate" is called, a failed "end" may have switched }
    const int calls[3][3] = { { C6_SWITCH_AT_END, 0, 1 }, { C6_SWITCH_WHEN_TOLD, 1, 0 },
                              { C6_SWITCH_UNKNOWN, 1, 1 } };
    // What "activate" answers: { rc, restart on it: known, unknown }
    const int answers[4][3] = { { 0, 1, 1 }, { -1, 0, 1 }, { 0x106, 0, 1 }, { 0x1503, 0, 0 } };
    for (int i = 0; i < 3; i++) {
        c6_switch_t how = (c6_switch_t)calls[i][0];
        expect("activate is called", c6_switch_activates(how), calls[i][1]);
        expect("end may switch", c6_switch_may_be_at_end(how), calls[i][2]);
        for (int k = 0; k < 4 && c6_switch_activates(how); k++) {
            expect("activate's answer", c6_switch_done(how, answers[k][0]),
                   answers[k][how == C6_SWITCH_UNKNOWN ? 2 : 1]);
        }
    }
}

static int judge_files(int n, char **paths)
{
    static uint8_t b[C6_IMAGE_MAX_SIZE + 1];
    for (int i = 0; i < n; i++) {
        FILE *f = fopen(paths[i], "rb");
        if (!f) return 1;
        size_t size = fread(b, 1, sizeof(b), f);
        fclose(f);
        c6_image_t img;
        c6_image_verdict_t v = c6_image_judge(b, size < C6_IMAGE_HEAD ? size : C6_IMAGE_HEAD,
                                              (uint32_t)size, 2, "", false, &img);
        printf("%s: %s, %s, %s\n", paths[i], img.version,
               v == C6_IMAGE_OK ? "head ok" : c6_image_reason(v),
               whole(b, size, 1400) ? "whole" : "BROKEN");
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc > 1) return judge_files(argc - 1, argv + 1);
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

    image(h, 13, "network_adapter", "2.12.13");
    h[23] = 0;
    check("no SHA-256 at the end", h, n, SIZE, 2, "2.12.1", false, C6_IMAGE_NO_SEAL);
    check("no SHA-256 at the end, forced", h, n, SIZE, 2, "2.12.1", true, C6_IMAGE_NO_SEAL);

    test_tail();
    test_version();
    test_file();
    test_switch();

    printf("c6_image: %d checks, %d failed\n", g_count, g_fail);
    return g_fail ? 1 : 0;
}
