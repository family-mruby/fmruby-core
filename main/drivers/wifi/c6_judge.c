#include "c6_judge.h"

static c6_state_t judge_silent(const c6_facts_t *f, uint32_t now_ms)
{
    // A finished scan or an answer from an access point (a wrong password
    // included) shows that the C6 does its work.
    if (f->wifi_alive) return C6_STATE_SILENT;
    if (f->wifi_refused) return C6_STATE_SUSPECT;
    if (f->wifi_starting && !f->wifi_started &&
        now_ms - f->wifi_start_ms >= C6_WIFI_START_WAIT_MS) {
        return C6_STATE_SUSPECT;
    }
    if (f->scan_failed && f->connect_failed) return C6_STATE_SUSPECT;
    return C6_STATE_SILENT;
}

c6_state_t c6_judge(const c6_facts_t *f, uint32_t host_major, uint32_t now_ms)
{
    switch (f->link) {
    case C6_LINK_NONE:
        return C6_STATE_UNKNOWN;
    case C6_LINK_CONNECTING:
        return now_ms - f->connect_ms >= C6_LINK_WAIT_MS ? C6_STATE_NO_LINK
                                                         : C6_STATE_UNKNOWN;
    case C6_LINK_FAILED:
        return C6_STATE_NO_LINK;
    case C6_LINK_UP:
        break;
    }
    if (!f->asked) return C6_STATE_UNKNOWN;
    if (!f->answered || f->major == 0) return judge_silent(f, now_ms);
    if (f->major < host_major) return C6_STATE_OLD;
    if (f->major > host_major) return C6_STATE_NEW;
    return C6_STATE_OK;
}

bool c6_judge_blocks(c6_state_t state)
{
    return state == C6_STATE_OLD || state == C6_STATE_NEW;
}

bool c6_judge_tells(c6_state_t state, bool optional)
{
    switch (state) {
    case C6_STATE_OLD:
    case C6_STATE_NEW:
    case C6_STATE_SUSPECT:
        return true;
    case C6_STATE_NO_LINK:
        return !optional;
    default:
        return false;
    }
}
