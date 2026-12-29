#pragma once

// Whether the wireless chip (the ESP32-C6 beside a P4) fits this firmware, from
// what was seen of it: the rules alone, without esp-hosted, so the host tests
// run them (test/c6_link/). c6_link.c gathers the facts.
//
// Only the major number decides: the esp-hosted lines 1.x and 2.x do not
// speak the same RPCs, versions within a line do. A C6 that gives no version
// is not called old -- one that is busy looks the same -- and WiFi starts as
// usual; it becomes suspect only when WiFi then fails in a way that points at
// the C6 rather than at the password or the access point.

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The numbers go to Ruby (FmrbSystem.c6_state); append only. */
typedef enum {
    C6_STATE_UNKNOWN = 0,   /* not looked at yet (or the radio is not used) */
    C6_STATE_OK,
    C6_STATE_OLD,           /* the C6 speaks an older line: not used */
    C6_STATE_NEW,           /* the C6 speaks a newer line: not used */
    C6_STATE_SILENT,        /* linked, but gives no version (or 0.x) */
    C6_STATE_SUSPECT,       /* silent, and WiFi failed on the C6's side */
    C6_STATE_NO_LINK,       /* nothing answers on the bus */
} c6_state_t;

typedef enum {
    C6_LINK_NONE = 0,
    C6_LINK_CONNECTING,
    C6_LINK_FAILED,
    C6_LINK_UP,
} c6_link_phase_t;

typedef struct {
    c6_link_phase_t link;
    uint32_t connect_ms;    /* when the connection was begun */
    bool asked;             /* the version was asked for */
    bool answered;          /* and came */
    uint32_t major, minor, patch;
    /* WiFi on the C6, looked at only when no version came */
    bool wifi_refused;      /* esp_wifi_init() or esp_wifi_start() failed */
    bool wifi_starting;     /* the start was accepted ... */
    uint32_t wifi_start_ms;
    bool wifi_started;      /* ... and STA_START came */
    bool scan_failed;       /* a scan was refused or never finished */
    bool connect_failed;    /* a connect was refused, or nothing ever came of it */
    bool wifi_alive;        /* a scan finished or the station joined or was turned away */
} c6_facts_t;

/* A link that is not up this long after it was begun is reported missing.
 * It stays correct afterwards: a late link makes it something else again. */
#define C6_LINK_WAIT_MS       20000
#define C6_WIFI_START_WAIT_MS 15000

/** What the facts say at now_ms. host_major: this firmware's esp-hosted line. */
c6_state_t c6_judge(const c6_facts_t *f, uint32_t host_major, uint32_t now_ms);

/** The radio is not to be started. */
bool c6_judge_blocks(c6_state_t state);

/** The user is told once per boot. optional: the C6 is an add-on this board
 *  may be without, so a missing one is not worth a notice. */
bool c6_judge_tells(c6_state_t state, bool optional);

#ifdef __cplusplus
}
#endif
