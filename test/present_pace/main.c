// fmrb_present_pace.c against a display side made of threads
// (rake present_pace:test).
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <unistd.h>

#include "fmrb_present_pace.h"
#include "fmrb_rtos.h"

static int s_failed;
static void check(const char *what, int ok)
{
    printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) s_failed = 1;
}

static uint32_t now_ms(void) { return fmrb_task_get_tick_count(); }

static uint8_t s_total = 250;  // near the wrap
static void display_did(int n) { s_total += (uint8_t)n; fmrb_present_pace_done(s_total); }

// Sends one present the way an app and the host task do; how long it took.
static uint32_t present(uint16_t canvas)
{
    uint32_t t = now_ms();
    fmrb_present_pace_begin(canvas);
    fmrb_present_pace_sent(canvas);
    return now_ms() - t;
}

static void *display_later(void *n)
{
    usleep(50 * 1000);
    display_did((int)(intptr_t)n);
    return NULL;
}

// A display side of 20 ms a frame, and the longest line of frames it saw.
static atomic_int s_line, s_line_max, s_stop;
static void *slow_display(void *arg)
{
    (void)arg;
    while (!s_stop || s_line > 0) {
        if (s_line == 0) { usleep(500); continue; }
        usleep(20 * 1000);
        s_line--;
        display_did(1);
    }
    return NULL;
}

int main(void)
{
    uint32_t t = 0;
    for (int i = 0; i < 20; i++) t += present(1);
    check("a display side that never reports is not waited for", t < 20);

    display_did(0);
    check("the first report starts even", present(1) + present(1) < 20);

    pthread_t th;
    pthread_create(&th, NULL, display_later, (void *)1);
    t = present(1);
    pthread_join(th, NULL);
    check("the third present waits for the first", t >= 40 && t < 200);
    check("another canvas does not wait", present(2) + present(2) < 20);
    display_did(4);
    check("all done over the wrap of the total", present(1) + present(1) + present(2) + present(2) < 20);
    display_did(4);

    fmrb_present_pace_begin(3);
    fmrb_present_pace_cancel(3);
    check("a cancelled one does not count", present(3) + present(3) < 20);
    display_did(2);

    fmrb_present_pace_begin(4);
    fmrb_present_pace_begin(4);
    fmrb_present_pace_sent(4);
    fmrb_present_pace_sent(4);
    fmrb_present_pace_unsent(2);
    check("one the link did not take does not count", present(4) + present(4) < 20);
    display_did(2);

    fmrb_present_pace_sent(9);  // the kernel's, nobody announced it
    check("one of the kernel's keeps the order", present(4) + present(4) < 20);
    display_did(1);
    pthread_create(&th, NULL, display_later, (void *)1);
    t = present(4);
    pthread_join(th, NULL);
    check("... and is counted", t >= 40 && t < 200);
    display_did(2);

    present(5);
    present(5);
    t = present(5);
    check("a stopped display side is given up on", t >= 900 && t < 1300);
    check("... and the next frame goes", present(5) < 20);
    s_total = 0;  // it restarted
    display_did(0);
    check("a restarted one is followed again", present(6) + present(6) < 20);
    display_did(8);

    pthread_create(&th, NULL, slow_display, NULL);
    for (int i = 0; i < 40; i++) {
        fmrb_present_pace_begin(7);
        int line = ++s_line;
        if (line > s_line_max) s_line_max = line;
        fmrb_present_pace_sent(7);
    }
    s_stop = 1;
    pthread_join(th, NULL);
    printf("  longest line behind a slow display side: %d\n", s_line_max);
    check("a fast app stays within the limit", s_line_max <= FMRB_PRESENT_PACE_MAX);

    uint32_t waits, ms, gave_up;
    fmrb_present_pace_stats(&waits, &ms, &gave_up);
    check("the counters", waits > 30 && ms > 500 && gave_up == 1);
    printf("present_pace: %s\n", s_failed ? "FAILED" : "ok");
    return s_failed;
}
