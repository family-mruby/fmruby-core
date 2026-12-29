#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "fmrb_err.h"

// The update of the C6's firmware (doc/c6_update). In the firmware that speaks
// esp-hosted 2.x, and in a build with FMRB_C6_UPDATE=1 (POST /c6/update).

typedef enum {
    C6_UPDATE_IDLE = 0,
    C6_UPDATE_CHECKING,     /* reading the file; nothing sent yet */
    C6_UPDATE_SENDING,
    C6_UPDATE_RESTARTING,   /* all sent and taken; this board restarts */
    C6_UPDATE_REFUSED,      /* the file will not do: nothing was sent */
    C6_UPDATE_FAILED,       /* stopped on the way (kept says what the C6 boots) */
} c6_update_state_t;

/* The numbers go to the desktop, which has the words; append only. */
typedef enum {
    C6_WHY_NONE = 0,
    C6_WHY_NO_FILE,         /* gone, or another version than was asked for */
    C6_WHY_UNREADABLE,
    C6_WHY_NOT_FOR_C6,      /* not an esp-hosted firmware that fits */
    C6_WHY_BROKEN,          /* its SHA-256 does not agree */
    C6_WHY_NOT_BEGUN,       /* the C6 did not begin */
    C6_WHY_CUT_OFF,         /* the C6 did not take a part */
    C6_WHY_NOT_ACCEPTED,    /* the C6 did not accept the whole */
    C6_WHY_NOT_SWITCHED,    /* the C6 did not say that it will boot it */
    C6_WHY_NO_MEMORY,
} c6_update_why_t;

typedef struct {
    c6_update_state_t state;
    uint32_t sent, total;   /* bytes */
    c6_update_why_t code;   /* REFUSED and FAILED: the reason ... */
    const char *why;        /* ... and in English; "" otherwise */
    bool kept;              /* the C6 certainly still boots the firmware it had */
    char to[33];            /* the file's version, "" before it is read */
} c6_update_status_t;

/**
 * @brief Ask for the C6's firmware to be rewritten over SDIO with a file on
 *        this board, under /usr/share, /tmp or /mnt/sd.
 *
 * Returns at once; c6_update_status() follows the work. The file is judged
 * first (c6_image.h, its size and SHA-256), and nothing is sent when it will
 * not do. After it is sent this board restarts, which resets the C6 too and
 * asks its version.
 * @param path   virtual path of the C6 app image
 * @param size   its size in bytes
 * @param sha256 its SHA-256, 64 hex digits
 * @param force  also a version the C6 runs already or of another line
 */
fmrb_err_t c6_update_request(const char *path, uint32_t size, const char *sha256, bool force);

/** @brief The same with the file of c6_update_file(), as long as that still
 *         finds this version. For the desktop, after the user said yes. */
fmrb_err_t c6_update_start(const char *version);

/** @brief The version of the file the C6 can be updated with (c6_file.h): one
 *         that fits this firmware and is not what the C6 runs (one that gives no version may
 *         run it already). "" for none, and while the C6 is not linked. Reads the heads of files. */
void c6_update_file(char *buf, size_t cap);

/** @brief How the update asked for last is getting on. Never waits. */
void c6_update_status(c6_update_status_t *out);

/** @brief The same in a line for the desktop: "<state> <percent> <code>", the
 *         state a word, "unsure" for a failure that is not kept. */
void c6_update_status_line(char *buf, size_t cap);

/** @brief An update waits or runs: no other RPC to the C6 now. */
bool c6_update_is_busy(void);

/** @brief The C6 was looked for in this boot: settle what an update left for
 *         it, and the file in the storage that is no longer needed. */
void c6_update_boot(void);

/** @brief WiFi has an address. */
void c6_update_wifi_up(void);

/** @brief The version an update sent just before this boot, once, when it is
 *         known what became of it (c6_link_version() now); "" otherwise. */
void c6_update_done(char *buf, size_t cap);
