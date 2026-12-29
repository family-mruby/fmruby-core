#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "fmrb_err.h"

// Builds with FMRB_C6_UPDATE=1 only (doc/c6_update).

typedef enum {
    C6_UPDATE_IDLE = 0,
    C6_UPDATE_CHECKING,     /* reading the file; nothing sent yet */
    C6_UPDATE_SENDING,
    C6_UPDATE_RESTARTING,   /* all sent and taken; this board restarts */
    C6_UPDATE_REFUSED,      /* the file will not do: nothing was sent */
    C6_UPDATE_FAILED,       /* stopped on the way: the C6 boots what it had */
} c6_update_state_t;

typedef struct {
    c6_update_state_t state;
    uint32_t sent, total;   /* bytes */
    const char *why;        /* REFUSED and FAILED: the reason; "" otherwise */
    char to[33];            /* the file's version, "" before it is read */
} c6_update_status_t;

/**
 * @brief Ask for the C6's firmware to be rewritten over SDIO with a file on
 *        this board, under /usr/share, /tmp or /mnt/sd.
 *
 * Returns at once; the work runs in the WiFi manager task and
 * c6_update_status() follows it. The file is judged first (c6_image.h, its
 * size and SHA-256), and nothing is sent when it will not do. After it is
 * sent this board restarts, which resets the C6 too and asks its version.
 * @param path   virtual path of the C6 app image
 * @param size   its size in bytes
 * @param sha256 its SHA-256, 64 hex digits
 * @param force  also a version the C6 runs already or of another line
 */
fmrb_err_t c6_update_request(const char *path, uint32_t size, const char *sha256, bool force);

/** @brief How the update asked for last is getting on. Never waits. */
void c6_update_status(c6_update_status_t *out);

/** @brief An update waits or runs: no other RPC to the C6 now. */
bool c6_update_is_busy(void);

/** @brief Do the update asked for. WiFi manager task only. */
void c6_update_run(void);
