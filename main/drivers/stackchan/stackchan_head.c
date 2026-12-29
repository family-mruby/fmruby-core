// The head (stackchan_head.h): the servos' power, their bus and the task that
// moves them. The rules are stackchan_motion.c's.
//
// The power is off from boot (lgfx_stackchan.hpp) and UART1 is closed, its two
// pins untouched, until the first look or gesture (or a person's arm). That
// one waits here while the task turns the servos on and finds out where they
// are; the app does not. After off only arm turns them on again.
// The servos do the way to a goal by themselves
// (a position and a time), so a goal is written once a move, not once a step.
// Five seconds after the last move they go limp; the next move first tells
// them to stay where they are, then goes on from there.
//
// One lock guards all of it, held for one look at the bus at most (~20 ms).
// off does not depend on it: it waits a little and cuts the power anyway.

#include "stackchan_head.h"
#include "fmrb_stackchan.h"
#include "stackchan_watch.h"

#include "fmrb_attr.h"
#include "fmrb_hal_time.h"
#include "fmrb_log.h"
#include "fmrb_pin_assign.h"
#include "fmrb_rtos.h"
#include "fmrb_task_config.h"
#include "fmrb_toml.h"

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_system.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "stackchan";

#define OWN_PATH         "/home/stackchan.toml"
#define SERVO_UART       UART_NUM_1
#define SERVO_BAUD       1000000
#define UART_RX_RING     256      // the driver wants more than the FIFO's 128
#define READ_WAIT_MS     8
#define LOCK_WAIT_MS     300
#define STEADY_MS        400      // a position is believed after this long the same
#define STEADY_TICKS     3
#define ARM_WAIT_MS      3000     // for both servos to say where they are
#define TICK_MS          SC_WRITE_MS
#define LIMP_MS          5000
#define APP_QUIET_MS     3000     // the app says nothing for this long: stop
#define READ_OLD_MS      1500

typedef enum { HEAD_OFF = 0, HEAD_STARTING, HEAD_ON } head_state_t;

typedef struct {
    bool     read;                // at least once since arm
    uint32_t at_ms;
    float    deg;
    int      tick, speed, load, volt10, temp;
} servo_t;

static fmrb_semaphore_t s_lock;   // made by the first command
static fmrb_task_handle_t s_task;
FMRB_EXT_RAM_BSS_ATTR static volatile head_state_t s_state;
FMRB_EXT_RAM_BSS_ATTR static bool s_uart, s_torque;
FMRB_EXT_RAM_BSS_ATTR static sc_centers_t s_centers;
FMRB_EXT_RAM_BSS_ATTR static float s_cap;
FMRB_EXT_RAM_BSS_ATTR static sc_motion_t s_motion;
FMRB_EXT_RAM_BSS_ATTR static servo_t s_servo[SC_AXES];
FMRB_EXT_RAM_BSS_ATTR static uint32_t s_moved_ms;
FMRB_EXT_RAM_BSS_ATTR static uint32_t s_held_ms;    // back in the range by then
FMRB_EXT_RAM_BSS_ATTR static sc_wake_t s_wake;

static uint32_t now_ms(void) { return (uint32_t)fmrb_hal_time_get_ms(); }

static bool lock(void) { return s_lock && fmrb_semaphore_take(s_lock, FMRB_MS_TO_TICKS(LOCK_WAIT_MS)); }
static void unlock(void) { fmrb_semaphore_give(s_lock); }

/* ---- the bus (locked) ---- */

static bool bus_open(void)
{
    if (s_uart) return true;
    const uart_config_t cfg = {
        .baud_rate = SERVO_BAUD, .data_bits = UART_DATA_8_BITS, .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1, .flow_ctrl = UART_HW_FLOWCTRL_DISABLE, .source_clk = UART_SCLK_DEFAULT,
    };
    if (uart_driver_install(SERVO_UART, UART_RX_RING, 0, 0, NULL, 0) != ESP_OK) return false;
    s_uart = true;
    return uart_param_config(SERVO_UART, &cfg) == ESP_OK &&
           uart_set_pin(SERVO_UART, FMRB_PIN_SERVO_TX, FMRB_PIN_SERVO_RX, UART_PIN_NO_CHANGE,
                        UART_PIN_NO_CHANGE) == ESP_OK;
}

// The pins go back to inputs: an idle line is high, and would feed the servos
// a little through their signal pin.
static void bus_close(void)
{
    if (!s_uart) return;
    uart_driver_delete(SERVO_UART);
    gpio_reset_pin(FMRB_PIN_SERVO_TX);
    gpio_pullup_dis(FMRB_PIN_SERVO_TX);
    gpio_reset_pin(FMRB_PIN_SERVO_RX);
    gpio_pullup_dis(FMRB_PIN_SERVO_RX);
    s_uart = false;
}

static void bus_send(const uint8_t *frame, size_t n)
{
    uart_write_bytes(SERVO_UART, frame, n);
    uart_wait_tx_done(SERVO_UART, FMRB_MS_TO_TICKS(20));
}

static bool bus_read(int axis, uint8_t reg, uint8_t *data, uint8_t len)
{
    uint8_t tx[SC_FRAME_CAP], rx[SC_FRAME_CAP * 2];
    const size_t n = sc_frame_read(tx, axis, reg, len);
    uart_flush_input(SERVO_UART);
    bus_send(tx, n);
    size_t got = 0;
    const uint32_t t0 = now_ms();
    while (now_ms() - t0 < READ_WAIT_MS && got < sizeof(rx)) {
        const int r = uart_read_bytes(SERVO_UART, rx + got, 1, FMRB_MS_TO_TICKS(2));
        if (r <= 0) continue;
        got += (size_t)r;
        if (sc_reply(rx, got, tx, n, axis, data, len)) return true;
    }
    return false;
}

// The only code that sends the servos a goal. sc_tick keeps it in the range.
static void write_goals(const sc_goals_t *g)
{
    int tick[SC_AXES];
    for (int a = 0; a < SC_AXES; a++) tick[a] = g->has[a] ? sc_tick(&s_centers, a, g->deg[a]) : -1;
    uint8_t tx[SC_FRAME_CAP];
    const size_t n = sc_frame_goals(tx, tick, g->ms);
    if (n) bus_send(tx, n);
}

static bool read_servo(int axis)
{
    uint8_t d[SC_PRESENT_LEN];
    if (!bus_read(axis, SC_REG_PRESENT, d, sizeof(d))) return false;
    // Just powered, a servo answers before it has measured anything: all zeros,
    // the voltage too (seen about 0.8 s after the power came on).
    if (d[6] == 0) return false;
    servo_t *s = &s_servo[axis];
    const int speed = d[2] << 8 | d[3], load = d[4] << 8 | d[5];
    s->tick = d[0] << 8 | d[1];
    s->speed = speed & 0x8000 ? -(speed & 0x7FFF) : speed;
    s->load = load & 0x400 ? -(load & 0x3FF) : load;
    s->volt10 = d[6];
    s->temp = d[7];
    s->deg = sc_deg(&s_centers, axis, s->tick);
    s->at_ms = now_ms();
    s->read = true;
    return true;
}

// The servo's goal becomes where it is now, or, from outside the range, the
// near end of it, slowly. Returns that goal; *ms, how long it takes, only grows.
static float hold(int axis, uint32_t *ms)
{
    sc_goals_t g = { 0 };
    sc_clamp(axis, s_servo[axis].deg, &g.deg[axis]);
    g.has[axis] = true;
    g.ms[axis] = sc_move_ms(axis, s_servo[axis].deg, g.deg[axis], SC_DPS_SLOW);
    write_goals(&g);
    if (g.ms[axis] > *ms) *ms = g.ms[axis];
    return g.deg[axis];
}

static bool limp(void)
{
    uint8_t tx[SC_FRAME_CAP], on[SC_AXES] = { 1, 1 };
    bus_send(tx, sc_frame_torque(tx, false));
    s_motion.n = s_motion.next = 0;
    bool ok = true;
    for (int a = 0; a < SC_AXES; a++) ok = bus_read(a, SC_REG_TORQUE, &on[a], 1) && on[a] == 0 && ok;
    s_torque = !ok;
    s_moved_ms = now_ms();   // not confirmed: again in LIMP_MS
    return ok;
}

// The power off and nothing left to do. Locked, or the lock was not to be had.
static bool cut(void)
{
    s_state = HEAD_OFF;
    s_torque = false;
    s_motion.n = s_motion.next = 0;
    return stackchan_servo_power(false) == FMRB_OK;
}

static void failed(const char *why)
{
    s_wake.told = false;
    s_wake.why = why;
    FMRB_LOGE(TAG, "head: %s: power %s", why, cut() ? "off" : "NOT CONFIRMED OFF");
}

/* ---- the task ---- */

static void tick(uint32_t n)
{
    if (!stackchan_watch_app_answers(APP_QUIET_MS)) {
        s_motion.n = s_motion.next = 0;   // the next app does not go where this one wanted
        if (s_torque) {
            FMRB_LOGW(TAG, "head: the app is gone or silent: limp");
            if (!limp()) failed("the servos did not go limp");
        }
        return;
    }
    const uint32_t now = now_ms();
    const bool busy = sc_motion_busy(&s_motion, now);
    if (busy) s_moved_ms = now;
    // One of the two each time while it moves, twice a second each at rest.
    if (busy || n % 5 == 0) read_servo((int)(busy ? n & 1 : n / 5 & 1));
    if (s_motion.next < s_motion.n && !s_torque) {
        if (!read_servo(SC_YAW) || !read_servo(SC_PITCH)) {
            s_motion.n = s_motion.next = 0;
            FMRB_LOGE(TAG, "head: the servos do not say where they are: not moving");
            return;
        }
        uint32_t ms = 0;
        const float pitch = hold(SC_PITCH, &ms), yaw = hold(SC_YAW, &ms);
        const float deg[SC_AXES] = { yaw, pitch };
        sc_motion_place(&s_motion, deg, now);
        s_held_ms = now + ms;
        uint8_t tx[SC_FRAME_CAP];
        bus_send(tx, sc_frame_torque(tx, true));
        s_torque = true;
        return;   // the way itself starts at a later tick
    }
    if ((int32_t)(now - s_held_ms) < 0) return;
    sc_goals_t g;
    if (sc_motion_step(&s_motion, now, s_cap, &g)) write_goals(&g);
    if (s_torque && !busy && now - s_moved_ms >= LIMP_MS) limp();
}

// Power on and wait until both servos say where they are. A servo starts by
// itself towards a goal of its own, fast, so from the first moment on it is
// told to be limp; and for a while after its first answer the position is not
// the real one, so a value counts once it has stayed the same for STEADY_MS.
// Nothing moves here: the first goal turns the torque on (tick()).
static const char *start(void)
{
    if (!lock()) return "the head is busy";
    if (s_state != HEAD_STARTING) {
        unlock();
        return NULL;
    }
    const bool open = bus_open();
    memset(s_servo, 0, sizeof(s_servo));
    const bool power = open && stackchan_servo_power(true) == FMRB_OK;
    unlock();
    if (!open) return "the servos' line does not open";
    if (!power) return "the servos' power does not come on";

    uint8_t limp_frame[SC_FRAME_CAP];
    const size_t limp_len = sc_frame_torque(limp_frame, false);
    int kept[SC_AXES] = { -1, -1 };
    uint32_t since[SC_AXES] = { 0 };
    const uint32_t t0 = now_ms();
    while (now_ms() - t0 < ARM_WAIT_MS) {
        if (!lock()) return "the head is busy";
        if (s_state != HEAD_STARTING) {   // off, maybe before the power came on
            cut();
            unlock();
            return NULL;
        }
        if (!stackchan_watch_app_answers(APP_QUIET_MS)) {
            unlock();
            return "the app is gone";
        }
        bool steady = true;
        for (int a = 0; a < SC_AXES; a++) {
            bus_send(limp_frame, limp_len);
            const uint32_t t = now_ms() - t0;
            const servo_t *s = &s_servo[a];
            if (!read_servo(a)) {
                steady = false;
                continue;
            }
            if (kept[a] < 0 || abs(s->tick - kept[a]) > STEADY_TICKS) {
                FMRB_LOGI(TAG, "head: servo %d after %u ms: %d (%.1f deg) speed %d %d.%d V %d C", a + 1,
                          (unsigned)t, s->tick, (double)s->deg, s->speed, s->volt10 / 10, s->volt10 % 10,
                          s->temp);
                kept[a] = s->tick;
                since[a] = t;
            }
            if (t - since[a] < STEADY_MS) steady = false;
        }
        if (steady) {
            const float deg[SC_AXES] = { s_servo[SC_YAW].deg, s_servo[SC_PITCH].deg };
            const bool ok = sc_present_ok(SC_YAW, deg[SC_YAW]) && sc_present_ok(SC_PITCH, deg[SC_PITCH]);
            if (ok) {
                s_moved_ms = s_held_ms = now_ms();
                sc_motion_place(&s_motion, deg, s_moved_ms);
                s_wake.why = NULL;
                s_state = HEAD_ON;
            }
            unlock();
            FMRB_LOGI(TAG, "head: steady after %u ms: yaw %.1f pitch %.1f", (unsigned)(now_ms() - t0),
                      (double)deg[SC_YAW], (double)deg[SC_PITCH]);
            return ok ? NULL : "a servo is where the head cannot be: are the centers right?";
        }
        unlock();
        fmrb_task_delay_ms(5);
    }
    return "the servos do not say where they are";
}

static void head_task(void *arg)
{
    (void)arg;
    for (uint32_t n = 0;; n++) {
        fmrb_task_delay_ms(TICK_MS);
        const char *why = s_state == HEAD_STARTING ? start() : NULL;
        if (!lock()) continue;
        if (why && s_state == HEAD_STARTING) failed(why);
        if (s_state == HEAD_ON) tick(n);
        if (s_state == HEAD_OFF) bus_close();
        unlock();
    }
}

/* ---- on and off ---- */

bool stackchan_head_off(void)
{
    // Before the lock: a stuck task must see it, and nothing starts after it.
    s_wake.barred = true;
    s_state = HEAD_OFF;
    const bool locked = lock();
    const bool ok = cut();
    if (locked) unlock();
    FMRB_LOGW(TAG, "head: power %s", ok ? "off" : "NOT CONFIRMED OFF");
    return ok;
}

bool stackchan_head_relax(void)
{
    bool ok = s_state == HEAD_OFF;
    if (!ok && lock()) {
        s_motion.n = s_motion.next = 0;
        ok = s_state != HEAD_ON || limp();   // until it is on it is limp anyway
        unlock();
    }
    FMRB_LOGW(TAG, "head: relax %s", ok ? "ok" : "NOT CONFIRMED");
    return ok;
}

// esp_restart runs this first.
static void at_restart(void)
{
    if (s_state == HEAD_OFF) return;
    stackchan_head_relax();
    stackchan_head_off();
}

// This unit's centers. No file, no number, no default: then nothing moves.
static void read_centers(sc_centers_t *c)
{
    static const char *const names[SC_AXES] = { "yaw_center", "pitch_center" };
    char err[64];
    bool found = false;
    toml_table_t *root = fmrb_toml_load_file_found(OWN_PATH, err, sizeof(err), &found);
    if (!root) return;
    const toml_table_t *t = toml_table_in(root, "servo");
    for (int a = 0; a < SC_AXES && t; a++) {
        const toml_datum_t d = toml_int_in(t, names[a]);
        if (d.ok && d.u.i >= 0 && d.u.i <= 1023) c->tick[a] = (int)d.u.i;
    }
    toml_free(root);
}

// The lock, made by whoever comes first (the app or the server).
static bool lock_made(void)
{
    if (s_lock) return true;
    fmrb_semaphore_t mine = fmrb_semaphore_create_mutex(), none = NULL;
    if (!mine) return false;
    if (!__atomic_compare_exchange_n(&s_lock, &none, mine, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
        fmrb_semaphore_delete(mine);
    }
    return true;
}

// Has the task turn the servos on. Locked, and they are off.
static const char *wake(const sc_centers_t *c, float cap)
{
    const char *why = sc_wake_ask(&s_wake);
    if (why) return why;
    if (!sc_centers_ok(c)) return "no servo centers in " OWN_PATH;
    if (!s_task) {
        if (fmrb_task_create_psram(head_task, "sc_head", FMRB_STACKCHAN_HEAD_TASK_STACK_SIZE, NULL,
                                   FMRB_STACKCHAN_HEAD_TASK_PRIORITY, &s_task) != FMRB_PASS) {
            s_task = NULL;
            return "no memory for the head's task";
        }
        esp_register_shutdown_handler(at_restart);
    }
    s_centers = *c;
    s_cap = cap;
    s_state = HEAD_STARTING;
    return NULL;
}

const char *stackchan_head_arm(float dps)
{
    const float cap = dps < SC_DPS_SLOW ? SC_DPS_SLOW : dps > SC_DPS_MAX ? SC_DPS_MAX : dps;
    sc_centers_t c = { { 0 } };
    if (!stackchan_watch_app_answers(APP_QUIET_MS)) return "the app is not running";
    read_centers(&c);
    if (!lock_made() || !lock()) return "the head is busy";
    s_wake = (sc_wake_t){ 0 };
    const char *why = NULL;
    if (s_state == HEAD_OFF) why = wake(&c, cap);
    else s_cap = cap;
    unlock();
    if (why) return why;
    const uint32_t t0 = now_ms();
    while (s_state == HEAD_STARTING && now_ms() - t0 < ARM_WAIT_MS + 1000) fmrb_task_delay_ms(20);
    if (s_state == HEAD_ON) return NULL;
    s_wake.told = true;
    return s_wake.why ? s_wake.why : "it did not come on";
}

bool stackchan_head_line(const char *line)
{
    if (strcmp(line, "@head off") == 0) stackchan_head_off();
    else if (strcmp(line, "@head relax") == 0) stackchan_head_relax();
    else return false;
    return true;
}

/* ---- the app ---- */

// target: for a look (n = 1), where each axis goes, the one left out too (NAN
// while that is not known).
static const char *set_keys(sc_key_t *keys, int n, float *target)
{
    if (!stackchan_watch_app_answers(APP_QUIET_MS)) return "the app is not running";
    sc_centers_t c = { { 0 } };
    if (s_state == HEAD_OFF && !s_wake.barred) read_centers(&c);
    if (!lock_made() || !lock()) return "the head is busy";
    const uint32_t now = now_ms();
    const char *why = NULL;
    if (s_state == HEAD_OFF) why = wake(&c, SC_DPS_MAX);
    else if (s_state == HEAD_ON &&
             (now - s_servo[SC_YAW].at_ms > READ_OLD_MS || now - s_servo[SC_PITCH].at_ms > READ_OLD_MS))
        why = "the servos do not say where they are";
    if (!why) {
        if (target) sc_motion_merge(&s_motion, keys);
        sc_motion_set(&s_motion, keys, n);   // the callers have looked at the numbers
        s_moved_ms = now;
    }
    for (int a = 0; a < SC_AXES && target && !why; a++) {
        // Limp, an axis is held where it is when the move begins.
        const float stay = s_state != HEAD_ON ? NAN : s_torque ? s_motion.to[a] : s_servo[a].deg;
        target[a] = NAN;
        sc_clamp(a, keys[0].has[a] ? keys[0].deg[a] : stay, &target[a]);
    }
    unlock();
    return why;
}

const char *stackchan_head_look(const double *yaw, const double *pitch, int speed, float target[2], bool *bad)
{
    sc_key_t k = { .dps = sc_speed_dps(speed) };
    const double *want[SC_AXES] = { yaw, pitch };
    *bad = true;
    for (int a = 0; a < SC_AXES; a++) {
        k.has[a] = want[a] != NULL;
        if (want[a] && !sc_clamp(a, *want[a], &k.deg[a])) return "not a number";
    }
    *bad = false;
    return set_keys(&k, 1, target);
}

const char *stackchan_head_play(const stackchan_key_t *keys, int n, bool *bad)
{
    FMRB_EXT_RAM_BSS_ATTR static sc_key_t k[SC_KEYS_MAX];   // one app calls this
    *bad = true;
    if (n < 1 || n > SC_KEYS_MAX) return "1 to 16 places";
    memset(k, 0, sizeof(k));
    for (int i = 0; i < n; i++) {
        const double want[SC_AXES] = { keys[i].yaw, keys[i].pitch };
        k[i].has[SC_YAW] = keys[i].has_yaw;
        k[i].has[SC_PITCH] = keys[i].has_pitch;
        for (int a = 0; a < SC_AXES; a++) {
            if (k[i].has[a] && !sc_clamp(a, want[a], &k[i].deg[a])) return "not a number";
        }
        if (keys[i].ms < 1 || keys[i].ms > SC_KEY_MS_MAX) return "1 to 5000 ms for a place";
        k[i].ms = (uint16_t)keys[i].ms;
    }
    *bad = false;
    return set_keys(k, n, NULL);
}

/* ---- what it says ---- */

bool stackchan_head_angles(float deg[SC_AXES])
{
    const uint32_t now = now_ms();
    if (s_state != HEAD_ON) return false;
    for (int a = 0; a < SC_AXES; a++) {
        if (now - s_servo[a].at_ms > READ_OLD_MS) return false;
        deg[a] = s_servo[a].deg;
    }
    return true;
}

void stackchan_head_json(char *out, size_t cap)
{
    static const char *const states[] = { "off", "starting", "on" };
    const int power = stackchan_servo_powered();
    const char *why = s_wake.why;
    int n = snprintf(out, cap, "{\"ok\":true,\"state\":\"%s\",\"power\":%s,\"torque\":%s,\"max_dps\":%d,"
                     "\"auto\":%s,\"error\":%s%s%s",
                     states[s_state], power < 0 ? "null" : power ? "true" : "false",
                     s_torque ? "true" : "false", (int)s_cap, s_wake.barred ? "false" : "true",
                     why ? "\"" : "", why ? why : "null", why ? "\"" : "");
    for (int a = 0; a < SC_AXES && n > 0 && (size_t)n < cap; a++) {
        const servo_t *s = &s_servo[a];
        const char *name = a == SC_YAW ? "yaw" : "pitch";
        if (s_state == HEAD_OFF || !s->read) {
            n += snprintf(out + n, cap - (size_t)n, ",\"%s\":null", name);
        } else {
            n += snprintf(out + n, cap - (size_t)n,
                          ",\"%s\":{\"deg\":%.1f,\"target\":%.1f,\"tick\":%d,\"load\":%d,\"volt\":%d.%d,"
                          "\"temp\":%d,\"age_ms\":%u}",
                          name, (double)s->deg, (double)s_motion.to[a], s->tick, s->load, s->volt10 / 10,
                          s->volt10 % 10, s->temp, (unsigned)(now_ms() - s->at_ms));
        }
    }
    if (n > 0 && (size_t)n < cap) snprintf(out + n, cap - (size_t)n, "}");
}
