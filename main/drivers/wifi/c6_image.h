#pragma once

// Whether a file is a firmware the ESP32-C6 beside a P4 may be given, from its
// first bytes and the SHA-256 it ends with: the rules alone, without
// esp-hosted, so the host tests run them (test/c6_link/). c6_update.c reads the
// file and does the hashing.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define C6_IMAGE_HEAD     288            /* the image header and the app description */
#define C6_IMAGE_SEAL     32             /* the SHA-256 at the end of the image */
#define C6_IMAGE_MIN_SIZE (256 * 1024)
#define C6_IMAGE_MAX_SIZE (1920 * 1024)  /* the C6's app partition (esp-hosted's table) */

typedef enum {
    C6_IMAGE_OK = 0,
    C6_IMAGE_BAD_SIZE,      /* shorter than a firmware, or too big for the C6 */
    C6_IMAGE_NOT_APP,       /* not an ESP-IDF app image */
    C6_IMAGE_OTHER_CHIP,    /* an app for another chip */
    C6_IMAGE_OTHER_APP,     /* a C6 app that is not the esp-hosted firmware */
    C6_IMAGE_OTHER_LINE,    /* does not fit this firmware (or gives no version) */
    C6_IMAGE_SAME,          /* the C6 runs this version already */
    C6_IMAGE_NO_SEAL,       /* built without the SHA-256 at its end */
    C6_IMAGE_MISSING,       /* no such file (c6_file.h) */
} c6_image_verdict_t;

typedef struct {
    char version[33];       /* "2.12.13", "" when the head could not be read */
    uint32_t major, minor, patch;
} c6_image_t;

/** Judge a file by its first C6_IMAGE_HEAD bytes (n: how many there were) and
 *  its size. running: the version the C6 gives, "" when it gives none.
 *  force passes over the version (OTHER_LINE, SAME) and nothing else. */
c6_image_verdict_t c6_image_judge(const uint8_t *head, size_t n, uint32_t size,
                                  uint32_t host_major, const char *running, bool force,
                                  c6_image_t *out);

/** Reads "2.12.13" (what follows the third number is ignored); false for less. */
bool c6_image_version(const char *text, uint32_t v[3]);

/** Tells the bytes the SHA-256 at the end covers from the SHA-256 itself, as
 *  the file goes by in pieces of any size. */
typedef struct {
    uint32_t size, at;
    uint8_t seal[C6_IMAGE_SEAL];
} c6_image_tail_t;

void c6_image_tail_init(c6_image_tail_t *t, uint32_t size);
/** The next n bytes: how many of them, from the first, are to be hashed. */
size_t c6_image_tail_feed(c6_image_tail_t *t, const uint8_t *p, size_t n);
/** All of the file went by and it ends with this SHA-256. */
bool c6_image_tail_ok(const c6_image_tail_t *t, const uint8_t sha256[C6_IMAGE_SEAL]);

/** Why not, in English for the log and the HTTP answer; "" for C6_IMAGE_OK. */
const char *c6_image_reason(c6_image_verdict_t verdict);

#ifdef __cplusplus
}
#endif
