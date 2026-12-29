#pragma once

// The file the update of the C6 is made from: where it is looked for, and when
// the one that came with the storage is no longer needed (doc/c6_update). The
// rules alone, for the host tests (test/c6_link/); c6_update.c does the work.

#include "c6_image.h"
#include "c6_judge.h"

#ifdef __cplusplus
extern "C" {
#endif

#define C6_FILE_DIR  "/usr/share/c6"
#define C6_FILE_NAME "esp32c6-hosted.bin"
/** The only file that is ever removed. */
#define C6_FILE_STORAGE C6_FILE_DIR "/" C6_FILE_NAME
/** Left by an update for the next boot: the version that was sent, a line. */
#define C6_FILE_MARK C6_FILE_DIR "/updated"

/** Whether an update can be offered: the C6 is linked and was asked for its
 *  version, whether it gave one or not. Without a link nothing can be sent. */
bool c6_file_wanted(c6_state_t state);

/** The places in the order they are tried; NULL after the last. /tmp has no
 *  folders, so there the file lies at its top. */
const char *c6_file_path(int i);

/** Judges the file at path (C6_IMAGE_MISSING when there is none). */
typedef c6_image_verdict_t (*c6_file_look_t)(const char *path, c6_image_t *img, void *arg);

/** The first place whose file will do, -1 for none. */
int c6_file_find(c6_file_look_t look, void *arg, c6_image_t *img);

typedef enum {
    C6_FILE_KEEP = 0,
    C6_FILE_REMOVE,
    C6_FILE_LATER,      /* ask again when WiFi has connected */
} c6_file_fate_t;

/** What becomes of C6_FILE_STORAGE in this boot. sent: the version an update
 *  sent just before it, "" when there was none; then the file goes only once
 *  the C6 gives that version and WiFi has connected through it. */
c6_file_fate_t c6_file_fate(c6_state_t state, const char *running, const char *sent,
                            bool wifi_connected);

#ifdef __cplusplus
}
#endif
