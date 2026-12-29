// Host tests for the rules about the ESP32-C6 beside a P4
// (main/drivers/wifi/c6_judge.c, doc/wifi_latency).

#include "c6_judge.h"

#include <stdio.h>

static int g_fail = 0;
static int g_count = 0;

#define NOW 100000u

static void check(const char *what, c6_facts_t f, uint32_t line, c6_state_t want,
                  bool blocks, bool tells, bool tells_addon)
{
    c6_state_t got = c6_judge(&f, line, NOW);
    g_count++;
    if (got != want || c6_judge_blocks(got) != blocks || c6_judge_tells(got, false) != tells ||
        c6_judge_tells(got, true) != tells_addon) {
        printf("FAIL %s: state %d (want %d), blocks %d, tells %d, add-on %d\n", what, got, want,
               c6_judge_blocks(got), c6_judge_tells(got, false), c6_judge_tells(got, true));
        g_fail++;
    }
}

static c6_facts_t version(uint32_t major, uint32_t minor, uint32_t patch)
{
    return (c6_facts_t){ .link = C6_LINK_UP, .asked = true, .answered = true,
                         .major = major, .minor = minor, .patch = patch };
}

static c6_facts_t silent(void)
{
    return (c6_facts_t){ .link = C6_LINK_UP, .asked = true };
}

int main(void)
{
    // The major number alone decides
    check("1.4.1 for 1.4.0", version(1, 4, 1), 1, C6_STATE_OK, false, false, false);
    check("2.12.1 for 2.x", version(2, 12, 1), 2, C6_STATE_OK, false, false, false);
    check("2.0.0 for 2.x", version(2, 0, 0), 2, C6_STATE_OK, false, false, false);
    check("1.4.1 for 2.x", version(1, 4, 1), 2, C6_STATE_OLD, true, true, true);
    check("2.12.1 for 1.4.0", version(2, 12, 1), 1, C6_STATE_NEW, true, true, true);
    check("3.0.0 for 2.x", version(3, 0, 0), 2, C6_STATE_NEW, true, true, true);

    // No version: started as usual, nothing told
    check("silent", silent(), 2, C6_STATE_SILENT, false, false, false);
    check("0.0.6", version(0, 0, 6), 1, C6_STATE_SILENT, false, false, false);

    // ... unless WiFi then fails on the C6's side
    c6_facts_t f = silent();
    f.wifi_refused = true;
    check("silent, WiFi refused", f, 1, C6_STATE_SUSPECT, false, true, true);
    f = version(0, 0, 6);
    f.wifi_refused = true;
    check("0.0.6, WiFi refused", f, 1, C6_STATE_SUSPECT, false, true, true);
    f = silent();
    f.wifi_starting = true;
    f.wifi_start_ms = NOW - C6_WIFI_START_WAIT_MS + 1;
    check("silent, still starting", f, 1, C6_STATE_SILENT, false, false, false);
    f.wifi_start_ms = NOW - C6_WIFI_START_WAIT_MS;
    check("silent, never started", f, 1, C6_STATE_SUSPECT, false, true, true);
    f.wifi_started = true;
    check("silent, started", f, 1, C6_STATE_SILENT, false, false, false);
    f.scan_failed = true;
    check("silent, a scan failed", f, 1, C6_STATE_SILENT, false, false, false);
    f.connect_failed = true;
    check("silent, scan and connect failed", f, 1, C6_STATE_SUSPECT, false, true, true);
    // A finished scan (no such network) or an access point that turned the
    // station away (a wrong password) is not the C6's doing
    f.wifi_alive = true;
    check("silent, alive", f, 1, C6_STATE_SILENT, false, false, false);
    f = silent();
    f.connect_failed = true;
    check("silent, a connect failed", f, 1, C6_STATE_SILENT, false, false, false);

    // WiFi failing beside a version that fits is not the C6's version
    f = version(1, 4, 1);
    f.wifi_refused = f.scan_failed = f.connect_failed = true;
    check("fits, WiFi fails", f, 1, C6_STATE_OK, false, false, false);

    // The link
    f = (c6_facts_t){ 0 };
    check("not looked at", f, 1, C6_STATE_UNKNOWN, false, false, false);
    f = (c6_facts_t){ .link = C6_LINK_CONNECTING, .connect_ms = NOW - C6_LINK_WAIT_MS + 1 };
    check("connecting", f, 1, C6_STATE_UNKNOWN, false, false, false);
    f.connect_ms = NOW - C6_LINK_WAIT_MS;
    check("connecting for too long", f, 1, C6_STATE_NO_LINK, false, true, false);
    f = (c6_facts_t){ .link = C6_LINK_FAILED };
    check("no link", f, 2, C6_STATE_NO_LINK, false, true, false);
    f = (c6_facts_t){ .link = C6_LINK_UP };
    check("linked, not asked yet", f, 2, C6_STATE_UNKNOWN, false, false, false);

    printf("c6_link: %d checks, %d failed\n", g_count, g_fail);
    return g_fail ? 1 : 0;
}
