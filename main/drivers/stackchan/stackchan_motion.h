#pragma once

/**
 * @file stackchan_motion.h
 * @brief The head's rules with no hardware in them: the range, the speeds,
 *        what to tell the servos and when, and the servos' frames
 *        (doc/stackchan/plan.md 3.2, 4.2).
 *
 * Angles are the API's, in degrees: yaw plus is the robot's own right, pitch
 * 0 is level and plus is up. Pure C over memory the caller owns, no locks:
 * tested on the host (test/stackchan, rake stackchan:test).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { SC_YAW = 0, SC_PITCH = 1, SC_AXES = 2 };

#define SC_YAW_MIN     (-90.0f)
#define SC_YAW_MAX     90.0f
#define SC_PITCH_MIN   10.0f
#define SC_PITCH_MAX   80.0f
#define SC_DPS_SLOW    15.0f    /**< degrees a second: staying put, back into the range, arm's own cap */
#define SC_DPS_MIN     30.0f    /**< speed 0: slower, the servos go unevenly */
#define SC_DPS_MAX     120.0f   /**< speed 100 */
#define SC_DPS_END     30.0f    /**< the pitch's cap within 10 degrees of either end */
#define SC_WRITE_MS    50       /**< between two goals: 20 a second at most */
#define SC_KEYS_MAX    16
#define SC_KEY_MS_MAX  5000

/* ---- the range ---- */

/** The servo positions of yaw 0 and pitch 0: this very unit's. */
typedef struct { int tick[SC_AXES]; } sc_centers_t;

/** @brief Whether these can be a K151's centers. */
bool sc_centers_ok(const sc_centers_t *c);

/** @brief deg inside the axis's range. False (out untouched) for a NaN or an
 *         infinity: that is not a place to go. */
bool sc_clamp(int axis, double deg, float *out);

/** @brief The goal for deg, always inside the range; -1 when it is no number. */
int sc_tick(const sc_centers_t *c, int axis, float deg);

/** @brief The angle of a position read back. */
float sc_deg(const sc_centers_t *c, int axis, int tick);

/** @brief Whether the head can really be there (wider than the range: with no
 *         power it may rest below it). */
bool sc_present_ok(int axis, float deg);

/** @brief Speed 0-100 in degrees a second. */
float sc_speed_dps(int speed);

/* ---- where it goes ---- */

/** One place to go to. */
typedef struct {
    bool     has[SC_AXES];    /**< an axis left out stays as it is */
    float    deg[SC_AXES];
    uint16_t ms;              /**< take this long; 0: as dps says */
    float    dps;
} sc_key_t;

typedef struct {
    sc_key_t keys[SC_KEYS_MAX];
    int      n, next;
    float    from[SC_AXES], to[SC_AXES];
    uint32_t t0;
    uint32_t ms[SC_AXES];
    uint32_t hold_ms;         /**< from t0: until the next key */
    uint32_t wrote_ms;
    bool     wrote;
} sc_motion_t;

/** What to tell the servos. */
typedef struct {
    bool     has[SC_AXES];
    float    deg[SC_AXES];
    uint32_t ms[SC_AXES];
} sc_goals_t;

/** @brief The head is here, on no way; the keys still to come stay. */
void sc_motion_place(sc_motion_t *m, const float deg[SC_AXES], uint32_t now_ms);

/** @brief Go there instead of whatever was going on (n at most SC_KEYS_MAX).
 *         The angles are clamped; false, and nothing changes, when one is no
 *         number or n is wrong. */
bool sc_motion_set(sc_motion_t *m, const sc_key_t *keys, int n);

/** @brief A look that came before this one and has not begun yet keeps the
 *         axis this one leaves out. */
void sc_motion_merge(const sc_motion_t *m, sc_key_t *look);

/** @brief Whether goals are to be written now. No axis goes faster than cap. */
bool sc_motion_step(sc_motion_t *m, uint32_t now_ms, float cap, sc_goals_t *out);

/** @brief Where the axis should be by now. */
float sc_motion_at(const sc_motion_t *m, int axis, uint32_t now_ms);

/** @brief Whether something is left to do. */
bool sc_motion_busy(const sc_motion_t *m, uint32_t now_ms);

/** @brief How long that way takes at dps, slower near the pitch's ends. */
uint32_t sc_move_ms(int axis, float from, float to, float dps);

/* ---- whether a command may turn the servos on ---- */

typedef struct {
    bool        barred;   /**< turned off by hand: not before arm or a restart */
    const char *why;      /**< the last try failed: this; NULL after a good one */
    bool        told;     /**< a command has been answered with it */
} sc_wake_t;

/** @brief NULL when it may, else why not. A failure is told once, and the
 *         command after that tries again. */
const char *sc_wake_ask(sc_wake_t *w);

/* ---- the servos' frames (SCS0009; ID 1 yaw, 2 pitch) ---- */

#define SC_FRAME_CAP     32
#define SC_REG_TORQUE    40
#define SC_REG_GOAL      42    /**< position, time (ms), speed: two bytes each, high first */
#define SC_REG_PRESENT   56    /**< position, speed, load, then voltage and temperature */
#define SC_PRESENT_LEN   8

/** @brief One frame for both servos, which they do not answer. ticks below 0
 *         are left out. Returns the length, 0 when nothing is left. */
size_t sc_frame_goals(uint8_t out[SC_FRAME_CAP], const int tick[SC_AXES], const uint32_t ms[SC_AXES]);
size_t sc_frame_torque(uint8_t out[SC_FRAME_CAP], bool on);
size_t sc_frame_read(uint8_t out[SC_FRAME_CAP], int axis, uint8_t reg, uint8_t len);

/** @brief The answer to a read, in what came back (our own frame may come
 *         back in front of it). False when it is not whole. */
bool sc_reply(const uint8_t *rx, size_t n, const uint8_t *sent, size_t sent_len,
              int axis, uint8_t *data, uint8_t len);

#ifdef __cplusplus
}
#endif
