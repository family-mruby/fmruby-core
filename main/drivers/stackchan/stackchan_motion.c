// The head's rules (stackchan_motion.h): range, speeds, the way there, the
// servos' frames. No hardware, no locks, no log.
//
// The frame layout and register numbers are the SCS series' (FTServo_Arduino,
// MIT, Copyright (c) 2024 ftservo); the code is written here, not copied.

#include "stackchan_motion.h"

#include <math.h>
#include <string.h>

#define TICKS_PER_DEG  3.2f     // 0.3125 degrees each

typedef struct {
    float min, max;             // the range
    float seen_min, seen_max;   // where the head can be
    float sign;                 // of ticks against degrees
    int   usual;                // the center as the maker sets it
} axis_t;

static const axis_t s_axes[SC_AXES] = {
    // Ticks go up towards the robot's own right (seen on a K151): this sign is
    // the one place that says so.
    [SC_YAW]   = { SC_YAW_MIN, SC_YAW_MAX, -128.0f, 128.0f, 1.0f, 460 },
    [SC_PITCH] = { SC_PITCH_MIN, SC_PITCH_MAX, -10.0f, 90.0f, 1.0f, 620 },
};
#define CENTER_SPREAD  100      // about 31 degrees off the usual one
#define TICK_MAX       1000

static int to_tick(const sc_centers_t *c, int axis, float deg)
{
    return c->tick[axis] + (int)lroundf(s_axes[axis].sign * deg * TICKS_PER_DEG);
}

bool sc_centers_ok(const sc_centers_t *c)
{
    for (int a = 0; a < SC_AXES; a++) {
        if (c->tick[a] < s_axes[a].usual - CENTER_SPREAD || c->tick[a] > s_axes[a].usual + CENTER_SPREAD) return false;
        const int lo = to_tick(c, a, s_axes[a].min), hi = to_tick(c, a, s_axes[a].max);
        if (lo < 0 || lo > TICK_MAX || hi < 0 || hi > TICK_MAX) return false;
    }
    return true;
}

bool sc_clamp(int axis, double deg, float *out)
{
    if (!isfinite(deg)) return false;
    const axis_t *x = &s_axes[axis];
    *out = deg < x->min ? x->min : deg > x->max ? x->max : (float)deg;
    return true;
}

int sc_tick(const sc_centers_t *c, int axis, float deg)
{
    float d;
    return sc_clamp(axis, deg, &d) ? to_tick(c, axis, d) : -1;
}

float sc_deg(const sc_centers_t *c, int axis, int tick)
{
    return s_axes[axis].sign * (float)(tick - c->tick[axis]) / TICKS_PER_DEG;
}

bool sc_present_ok(int axis, float deg)
{
    return deg >= s_axes[axis].seen_min && deg <= s_axes[axis].seen_max;
}

float sc_speed_dps(int speed)
{
    if (speed < 0) speed = 0;
    if (speed > 100) speed = 100;
    return SC_DPS_MIN + (SC_DPS_MAX - SC_DPS_MIN) * (float)speed / 100.0f;
}

uint32_t sc_move_ms(int axis, float from, float to, float dps)
{
    const float lo = fminf(from, to), hi = fmaxf(from, to);
    if (axis == SC_PITCH && (lo < SC_PITCH_MIN + 10.0f || hi > SC_PITCH_MAX - 10.0f)) dps = fminf(dps, SC_DPS_END);
    return (uint32_t)ceilf((hi - lo) * 1000.0f / fmaxf(dps, 1.0f));
}

void sc_motion_place(sc_motion_t *m, const float deg[SC_AXES], uint32_t now_ms)
{
    for (int a = 0; a < SC_AXES; a++) {
        m->from[a] = m->to[a] = deg[a];
        m->ms[a] = 0;
    }
    m->t0 = now_ms;
    m->hold_ms = 0;
}

bool sc_motion_set(sc_motion_t *m, const sc_key_t *keys, int n)
{
    if (n < 1 || n > SC_KEYS_MAX) return false;
    float deg;
    for (int i = 0; i < n; i++) {
        for (int a = 0; a < SC_AXES; a++) {
            if (keys[i].has[a] && !sc_clamp(a, keys[i].deg[a], &deg)) return false;
        }
    }
    for (int i = 0; i < n; i++) {
        m->keys[i] = keys[i];
        for (int a = 0; a < SC_AXES; a++) {
            if (keys[i].has[a]) sc_clamp(a, keys[i].deg[a], &m->keys[i].deg[a]);
        }
    }
    m->n = n;
    m->next = 0;
    return true;
}

void sc_motion_merge(const sc_motion_t *m, sc_key_t *look)
{
    const sc_key_t *before = &m->keys[0];
    if (m->n != 1 || m->next != 0 || before->ms != 0) return;   // none waits, or it is a gesture
    for (int a = 0; a < SC_AXES; a++) {
        if (look->has[a] || !before->has[a]) continue;
        look->has[a] = true;
        look->deg[a] = before->deg[a];
    }
}

float sc_motion_at(const sc_motion_t *m, int axis, uint32_t now_ms)
{
    const uint32_t t = now_ms - m->t0;
    if (t >= m->ms[axis]) return m->to[axis];
    return m->from[axis] + (m->to[axis] - m->from[axis]) * (float)t / (float)m->ms[axis];
}

bool sc_motion_busy(const sc_motion_t *m, uint32_t now_ms)
{
    return m->next < m->n || now_ms - m->t0 < m->hold_ms;
}

bool sc_motion_step(sc_motion_t *m, uint32_t now_ms, float cap, sc_goals_t *out)
{
    if (m->next >= m->n) return false;
    if (m->wrote && now_ms - m->wrote_ms < SC_WRITE_MS) return false;
    // The first key goes at once, the others when the one before is done.
    if (m->next > 0 && now_ms - m->t0 < m->hold_ms) return false;
    const sc_key_t *k = &m->keys[m->next++];
    uint32_t hold = k->ms;
    for (int a = 0; a < SC_AXES; a++) {
        const float at = sc_motion_at(m, a, now_ms);
        out->has[a] = k->has[a];
        if (k->has[a]) {
            const uint32_t least = sc_move_ms(a, at, k->deg[a], k->ms ? cap : fminf(k->dps, cap));
            m->to[a] = k->deg[a];
            m->ms[a] = k->ms > least ? k->ms : least;
        } else {
            // The rest of the way it is on stays as it is.
            const uint32_t gone = now_ms - m->t0;
            m->ms[a] = gone < m->ms[a] ? m->ms[a] - gone : 0;
        }
        m->from[a] = at;
        out->deg[a] = m->to[a];
        out->ms[a] = m->ms[a];
        if (m->ms[a] > hold) hold = m->ms[a];
    }
    m->t0 = now_ms;
    m->hold_ms = hold;
    m->wrote = true;
    m->wrote_ms = now_ms;
    return true;
}

const char *sc_wake_ask(sc_wake_t *w)
{
    if (w->barred) return "the servos were turned off: POST /servo/arm turns them on";
    if (!w->why || w->told) return NULL;
    w->told = true;
    return w->why;
}

/* ---- frames ---- */

#define INST_READ        0x02
#define INST_SYNC_WRITE  0x83
#define ID_ALL           0xFE
#define ID_OF(axis)      ((uint8_t)((axis) + 1))

static uint8_t check(const uint8_t *p, size_t n)
{
    uint8_t sum = 0;
    while (n--) sum = (uint8_t)(sum + *p++);
    return (uint8_t)~sum;
}

// FF FF id len ... check, over a body of n bytes already at out + 4.
static size_t seal(uint8_t *out, uint8_t id, size_t n)
{
    out[0] = out[1] = 0xFF;
    out[2] = id;
    out[3] = (uint8_t)(n + 1);
    out[4 + n] = check(out + 2, n + 2);
    return n + 5;
}

static uint8_t *put16(uint8_t *p, uint32_t v)
{
    if (v > 0x7FFF) v = 0x7FFF;
    *p++ = (uint8_t)(v >> 8);
    *p++ = (uint8_t)v;
    return p;
}

size_t sc_frame_goals(uint8_t out[SC_FRAME_CAP], const int tick[SC_AXES], const uint32_t ms[SC_AXES])
{
    uint8_t *p = out + 4;
    *p++ = INST_SYNC_WRITE;
    *p++ = SC_REG_GOAL;
    *p++ = 6;
    uint8_t *const first = p;
    for (int a = 0; a < SC_AXES; a++) {
        if (tick[a] < 0) continue;
        *p++ = ID_OF(a);
        p = put16(p, (uint32_t)tick[a]);
        p = put16(p, ms[a] < 20 ? 20 : ms[a]);   // 0 would be "as fast as it can"
        p = put16(p, 0);
    }
    return p == first ? 0 : seal(out, ID_ALL, (size_t)(p - out - 4));
}

size_t sc_frame_torque(uint8_t out[SC_FRAME_CAP], bool on)
{
    const uint8_t body[] = { INST_SYNC_WRITE, SC_REG_TORQUE, 1, ID_OF(SC_YAW), on, ID_OF(SC_PITCH), on };
    memcpy(out + 4, body, sizeof(body));
    return seal(out, ID_ALL, sizeof(body));
}

size_t sc_frame_read(uint8_t out[SC_FRAME_CAP], int axis, uint8_t reg, uint8_t len)
{
    out[4] = INST_READ;
    out[5] = reg;
    out[6] = len;
    return seal(out, ID_OF(axis), 3);
}

bool sc_reply(const uint8_t *rx, size_t n, const uint8_t *sent, size_t sent_len,
              int axis, uint8_t *data, uint8_t len)
{
    if (n >= sent_len && memcmp(rx, sent, sent_len) == 0) {
        rx += sent_len;
        n -= sent_len;
    }
    const size_t whole = (size_t)len + 6;   // FF FF id len status data check
    for (; n >= whole; rx++, n--) {
        if (rx[0] != 0xFF || rx[1] != 0xFF || rx[2] != ID_OF(axis) || rx[3] != len + 2) continue;
        if (check(rx + 2, (size_t)len + 3) != rx[whole - 1]) continue;
        memcpy(data, rx + 5, len);
        return true;
    }
    return false;
}
