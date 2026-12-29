// Host test of the head's rules (main/drivers/stackchan/stackchan_motion.c):
// the range, the speeds, commands that keep coming, the servos' frames.

#include "stackchan_motion.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

extern int s_fail, s_run;
#define CHECK(c) do { s_run++; if (!(c)) { s_fail++; printf("%s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static const sc_centers_t USUAL = { { 460, 620 } };   // the maker's

static sc_key_t look(double yaw, double pitch, float dps)
{
    return (sc_key_t){ .has = { true, true }, .deg = { (float)yaw, (float)pitch }, .dps = dps };
}

static void range(void)
{
    float d = 7;
    CHECK(!sc_clamp(SC_YAW, NAN, &d) && !sc_clamp(SC_YAW, INFINITY, &d) && !sc_clamp(SC_PITCH, -INFINITY, &d) && d == 7);
    CHECK(sc_clamp(SC_YAW, 1e30, &d) && d == 90);
    CHECK(sc_clamp(SC_YAW, -90.01, &d) && d == -90);
    CHECK(sc_clamp(SC_PITCH, 9.99, &d) && d == 10);
    CHECK(sc_clamp(SC_PITCH, 1000, &d) && d == 80);
    CHECK(sc_clamp(SC_PITCH, 45.5, &d) && d == 45.5f);

    // Yaw plus is the robot's right, where the ticks go up.
    CHECK(sc_tick(&USUAL, SC_YAW, 0) == 460 && sc_tick(&USUAL, SC_YAW, 90) == 748 && sc_tick(&USUAL, SC_YAW, -90) == 172);
    CHECK(sc_tick(&USUAL, SC_PITCH, 10) == 652 && sc_tick(&USUAL, SC_PITCH, 80) == 876);
    // The last clamp, on the way to the servo.
    CHECK(sc_tick(&USUAL, SC_YAW, 5000) == 748 && sc_tick(&USUAL, SC_PITCH, -5000) == 652);
    CHECK(sc_tick(&USUAL, SC_PITCH, NAN) == -1 && sc_tick(&USUAL, SC_YAW, INFINITY) == -1);
    CHECK(sc_deg(&USUAL, SC_YAW, 748) == 90 && sc_deg(&USUAL, SC_PITCH, 652) == 10);

    CHECK(sc_centers_ok(&USUAL));
    const sc_centers_t bad[] = { { { 0, 0 } }, { { 460, 0 } }, { { 0, 620 } }, { { -1, 620 } }, { { 460, 1023 } },
                                 { { 460, 721 } }, { { 359, 620 } }, { { 2147483647, 620 } } };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) CHECK(!sc_centers_ok(&bad[i]));
    CHECK(sc_present_ok(SC_PITCH, 0) && !sc_present_ok(SC_PITCH, -11) && !sc_present_ok(SC_PITCH, 91));
    CHECK(!sc_present_ok(SC_YAW, 129) && !sc_present_ok(SC_YAW, NAN));
}

static void speeds(void)
{
    CHECK(sc_speed_dps(0) == 30 && sc_speed_dps(50) == 75 && sc_speed_dps(100) == 120 && sc_speed_dps(-5) == 30 && sc_speed_dps(1000) == 120);
    CHECK(sc_move_ms(SC_YAW, -90, 90, 120) == 1500);
    CHECK(sc_move_ms(SC_PITCH, 30, 60, 60) == 500);
    // Within 10 degrees of an end: 30 degrees a second at most.
    CHECK(sc_move_ms(SC_PITCH, 10, 25, 120) == 500 && sc_move_ms(SC_PITCH, 60, 75, 120) == 500);
    CHECK(sc_move_ms(SC_PITCH, 15, 10, 15) == 334);
    CHECK(sc_move_ms(SC_YAW, 0, 0, 0) == 0);
}

static void moving(void)
{
    static sc_motion_t m;
    sc_goals_t g;
    const float start[SC_AXES] = { 0, 10 };
    sc_motion_place(&m, start, 1000);
    CHECK(!sc_motion_step(&m, 1000, 120, &g) && !sc_motion_busy(&m, 1000));

    sc_key_t k = look(500, -20, 30);
    CHECK(sc_motion_set(&m, &k, 1) && sc_motion_step(&m, 1000, 120, &g));
    CHECK(g.has[SC_YAW] && g.deg[SC_YAW] == 90 && g.ms[SC_YAW] == 3000 && g.deg[SC_PITCH] == 10 && g.ms[SC_PITCH] == 0);
    CHECK(!sc_motion_step(&m, 1100, 120, &g) && sc_motion_busy(&m, 3999) && !sc_motion_busy(&m, 4000));
    CHECK(sc_motion_at(&m, SC_YAW, 2000) == 30);

    // Another one before it is there: from where it is, and only the last of
    // many; never two goals within 50 ms; never faster than the cap.
    k = look(-60, 10, 120);
    CHECK(sc_motion_set(&m, &k, 1));
    k = look(0, 10, 120);
    CHECK(sc_motion_set(&m, &k, 1) && sc_motion_step(&m, 2000, 15, &g) && g.deg[SC_YAW] == 0 && g.ms[SC_YAW] == 2000);
    CHECK(sc_motion_set(&m, &k, 1) && !sc_motion_step(&m, 2049, 15, &g) && sc_motion_step(&m, 2050, 15, &g));
    int goals = 0;
    for (uint32_t t = 3000; t < 4000; t++) {
        k = look((int)(t % 181) - 90, 10 + t % 71, 120);
        CHECK(sc_motion_set(&m, &k, 1));
        if (sc_motion_step(&m, t, 120, &g)) {
            goals++;
            CHECK(g.deg[SC_YAW] >= -90 && g.deg[SC_YAW] <= 90 && g.deg[SC_PITCH] >= 10 && g.deg[SC_PITCH] <= 80);
        }
    }
    CHECK(goals == 20);

    // One axis alone: the other goes on where it was going.
    sc_motion_place(&m, start, 10000);
    k = look(90, 10, 30);
    CHECK(sc_motion_set(&m, &k, 1) && sc_motion_step(&m, 10000, 120, &g));
    k = (sc_key_t){ .has = { false, true }, .deg = { NAN, 40 }, .dps = 30 };
    CHECK(sc_motion_set(&m, &k, 1) && sc_motion_step(&m, 11000, 120, &g));
    CHECK(!g.has[SC_YAW] && g.has[SC_PITCH] && g.ms[SC_PITCH] == 1000);
    CHECK(sc_motion_busy(&m, 12999) && sc_motion_at(&m, SC_YAW, 12000) == 60 && sc_motion_at(&m, SC_YAW, 13000) == 90);

    // Two looks before the first has begun, an axis each: both count. A
    // gesture that has not begun does not.
    sc_motion_place(&m, start, 15000);
    k = (sc_key_t){ .has = { true, false }, .deg = { 30, 0 }, .dps = 30 };
    CHECK(sc_motion_set(&m, &k, 1));
    k = (sc_key_t){ .has = { false, true }, .deg = { 0, 40 }, .dps = 30 };
    sc_motion_merge(&m, &k);
    CHECK(sc_motion_set(&m, &k, 1) && sc_motion_step(&m, 15000, 120, &g));
    CHECK(g.has[SC_YAW] && g.deg[SC_YAW] == 30 && g.has[SC_PITCH] && g.deg[SC_PITCH] == 40);
    k = (sc_key_t){ .has = { false, true }, .deg = { 0, 50 }, .dps = 30 };
    sc_motion_merge(&m, &k);                         // begun: it goes on by itself
    CHECK(!k.has[SC_YAW] && k.deg[SC_PITCH] == 50);
    sc_key_t tilt = { .has = { true, true }, .deg = { 10, 20 }, .ms = 500 };
    CHECK(sc_motion_set(&m, &tilt, 1));
    sc_motion_merge(&m, &k);
    CHECK(!k.has[SC_YAW]);

    // The servos coming on: the head is found somewhere, what waits still goes.
    CHECK(sc_motion_set(&m, &k, 1));
    sc_motion_place(&m, start, 16000);
    CHECK(sc_motion_step(&m, 16000, 120, &g) && g.deg[SC_PITCH] == 50);

    // No number: refused whole, and what goes on goes on.
    sc_key_t two[2] = { look(1, 20, 30), look(NAN, 20, 30) };
    const sc_motion_t before = m;
    CHECK(!sc_motion_set(&m, two, 2) && !sc_motion_set(&m, two, 0) && !sc_motion_set(&m, two, SC_KEYS_MAX + 1));
    CHECK(memcmp(&before, &m, sizeof(m)) == 0);

    // A gesture: one place after the other, longer than asked where the cap
    // or the end of the range wants it; a look in the middle ends it.
    sc_motion_place(&m, start, 20000);
    sc_key_t nod[2] = { { .has = { false, true }, .deg = { 0, 22 }, .ms = 600 },
                        { .has = { false, true }, .deg = { 0, 10 }, .ms = 100 } };
    CHECK(sc_motion_set(&m, nod, 2) && sc_motion_step(&m, 20000, 120, &g) && g.ms[SC_PITCH] == 600);
    CHECK(!sc_motion_step(&m, 20599, 120, &g));
    CHECK(sc_motion_step(&m, 20600, 120, &g) && g.ms[SC_PITCH] == 400 && !sc_motion_step(&m, 30000, 120, &g));
    CHECK(sc_motion_set(&m, nod, 2) && sc_motion_step(&m, 40000, 120, &g));
    k = look(5, 10, 30);
    CHECK(sc_motion_set(&m, &k, 1) && sc_motion_step(&m, 40100, 120, &g) && !sc_motion_step(&m, 50000, 120, &g));

    // The clock goes around after 49 days.
    sc_motion_place(&m, start, 0xFFFFFF00u);
    k = look(30, 10, 30);
    CHECK(sc_motion_set(&m, &k, 1) && sc_motion_step(&m, 0xFFFFFF00u, 120, &g));
    CHECK(sc_motion_busy(&m, 0x100) && sc_motion_at(&m, SC_YAW, 0x100) > 15 && !sc_motion_busy(&m, 1000));
}

static void waking(void)
{
    sc_wake_t w = { 0 };
    CHECK(sc_wake_ask(&w) == NULL);
    w.why = "no";                                    // it failed: told once
    CHECK(sc_wake_ask(&w) == w.why && sc_wake_ask(&w) == NULL && sc_wake_ask(&w) == NULL);
    w.barred = true;                                 // turned off: every time
    CHECK(sc_wake_ask(&w) && sc_wake_ask(&w) && sc_wake_ask(&w) != w.why);
}

static void frames(void)
{
    uint8_t f[SC_FRAME_CAP], d[SC_PRESENT_LEN];
    // A read of two bytes at 56 of servo 1.
    const uint8_t rd[] = { 0xFF, 0xFF, 0x01, 0x04, 0x02, 0x38, 0x02, 0xBE };
    const size_t n = sc_frame_read(f, SC_YAW, 56, 2);
    CHECK(n == sizeof(rd) && memcmp(f, rd, n) == 0);
    const uint8_t off[] = { 0xFF, 0xFF, 0xFE, 0x08, 0x83, 0x28, 0x01, 0x01, 0x00, 0x02, 0x00, 0x4A };
    CHECK(sc_frame_torque(f, false) == sizeof(off) && memcmp(f, off, sizeof(off)) == 0);
    int tick[SC_AXES] = { -1, 652 };
    uint32_t ms[SC_AXES] = { 0, 1000 };
    const uint8_t goal[] = { 0xFF, 0xFF, 0xFE, 0x0B, 0x83, 0x2A, 0x06, 0x02, 0x02, 0x8C, 0x03, 0xE8, 0x00, 0x00, 0xC8 };
    CHECK(sc_frame_goals(f, tick, ms) == sizeof(goal) && memcmp(f, goal, sizeof(goal)) == 0);
    tick[SC_PITCH] = -1;
    CHECK(sc_frame_goals(f, tick, ms) == 0);
    tick[SC_YAW] = tick[SC_PITCH] = 652;
    CHECK(sc_frame_goals(f, tick, ms) == 22 && f[10] == 0 && f[11] == 20);   // never "at once"

    // The answer, with our frame in front of it, late bytes, or broken.
    const uint8_t good[] = { 0xFF, 0xFF, 0x01, 0x04, 0x00, 0x01, 0xCC, 0x2D };
    uint8_t rx[32];
    memcpy(rx, rd, 8);
    memcpy(rx + 8, good, 8);
    CHECK(sc_reply(rx, 16, rd, 8, SC_YAW, d, 2) && d[0] == 1 && d[1] == 0xCC);
    CHECK(!sc_reply(rx, 8, rd, 8, SC_YAW, d, 2));      // only our own
    CHECK(!sc_reply(rx, 15, rd, 8, SC_YAW, d, 2));
    CHECK(sc_reply(good, 8, rd, 8, SC_YAW, d, 2) && !sc_reply(good, 8, rd, 8, SC_PITCH, d, 2));
    rx[0] = 0x00;
    memcpy(rx + 1, good, 8);
    CHECK(sc_reply(rx, 9, rd, 8, SC_YAW, d, 2));
    rx[7] ^= 1;
    CHECK(!sc_reply(rx, 9, rd, 8, SC_YAW, d, 2) && !sc_reply(rx, 0, rd, 8, SC_YAW, d, 2));
}

void test_motion(void)
{
    range();
    speeds();
    moving();
    waking();
    frames();
}
