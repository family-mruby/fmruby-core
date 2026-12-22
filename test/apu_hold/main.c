/*
 * Holding the song on MAIN (apuif_main_hold: FmrbAudio#pause and #resume)
 * with the real APU: a note with a decaying envelope is held in the middle,
 * and what comes out after must be, sample for sample, what would have come
 * without the hold. SUB keeps sounding meanwhile. fmruby-graphics-audio has
 * the same function in its two apu_if files.
 *
 * Run by `rake apu:test` (part of `rake test`).
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <sys/wait.h>
#include <unistd.h>

#include "apu_if.h"

#define FRAME   1024
#define BEFORE  10
#define HELD    40
#define AFTER   30
#define UNITY   65536u

static int s_fail;
static int s_pass;

#define CHECK(cond, ...) do { \
    if (cond) { s_pass++; } else { s_fail++; printf("FAIL %s:%d: ", __func__, __LINE__); \
        printf(__VA_ARGS__); printf("\n"); } } while (0)

/* A pulse, a triangle and a noise on the instance, the pulse and the noise
 * fading by their envelopes and their length counters. */
static void start_notes(int instance)
{
    apuif_select(instance);
    apuif_write_reg(0x4015, 0x00);
    apuif_write_reg(0x4015, 0x0F);
    apuif_write_reg(0x4000, 0x8F);
    apuif_write_reg(0x4001, 0x08);
    apuif_write_reg(0x4002, 0xFD);
    apuif_write_reg(0x4003, 0x08);
    apuif_write_reg(0x4008, 0xFF);
    apuif_write_reg(0x400A, 0x7E);
    apuif_write_reg(0x400B, 0x08);
    apuif_write_reg(0x400C, 0x0F);
    apuif_write_reg(0x400E, 0x05);
    apuif_write_reg(0x400F, 0x08);
}

static int frame(int16_t *out)
{
    memset(out, 0, FRAME * sizeof(*out));
    return apuif_process_mix(out, FRAME, UNITY);
}

static int peak(const int16_t *s, int n)
{
    int lo = 32767, hi = -32768;
    for (int i = 0; i < n; i++) {
        if (s[i] < lo) lo = s[i];
        if (s[i] > hi) hi = s[i];
    }
    return n > 0 ? hi - lo : 0;
}

/* Plays the notes on MAIN for `total` sounding frames into out, holding for
 * HELD frames after BEFORE when asked. Returns the samples written. */
static int play(int16_t *out, int hold, int *held_peak)
{
    int16_t buf[FRAME];
    int at = 0;
    start_notes(APUIF_INSTANCE_MAIN);
    for (int f = 0; f < BEFORE + AFTER; f++) {
        if (hold && f == BEFORE) {
            apuif_main_hold(1);
            for (int h = 0; h < HELD; h++) {
                int n = frame(buf);
                int p = peak(buf, n);
                if (p > *held_peak) *held_peak = p;
            }
            apuif_main_hold(0);
        }
        int n = frame(buf);
        memcpy(out + at, buf, (size_t)n * sizeof(*buf));
        at += n;
    }
    return at;
}

/* play() from a freshly made APU: in a child, as the APU cannot be made anew. */
static int play_fresh(int16_t *out, int max, int hold, int *held_peak)
{
    int fd[2];
    if (pipe(fd) != 0) return -1;
    fflush(stdout);
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        static int16_t song[(BEFORE + AFTER) * FRAME];
        int head[2] = { 0, 0 };
        apuif_init();
        apuif_init_sub();
        head[0] = play(song, hold, &head[1]);
        FILE *w = fdopen(fd[1], "wb");
        fwrite(head, sizeof(head), 1, w);
        fwrite(song, sizeof(*song), (size_t)head[0], w);
        fclose(w);
        _exit(0);
    }
    close(fd[1]);
    int head[2] = { -1, -1 };
    FILE *r = fdopen(fd[0], "rb");
    if (fread(head, sizeof(head), 1, r) != 1 || head[0] > max ||
        fread(out, sizeof(*out), (size_t)head[0], r) != (size_t)head[0]) head[0] = -1;
    fclose(r);
    waitpid(pid, NULL, 0);
    *held_peak = head[1];
    return head[0];
}

int main(void)
{
    static int16_t plain[(BEFORE + AFTER) * FRAME], held[(BEFORE + AFTER) * FRAME];
    const int max = (BEFORE + AFTER) * FRAME;
    int16_t buf[FRAME];

    int none = 0, quiet = 0;
    int a = play_fresh(plain, max, 0, &none);
    int b = play_fresh(held, max, 1, &quiet);
    CHECK(quiet == 0, "MAIN sounded while held (peak %d)", quiet);
    CHECK(a > 0 && peak(plain, a) > 0, "the notes made no sound");
    CHECK(a == b, "%d samples against %d", a, b);
    CHECK(a > 0 && a == b && memcmp(plain, held, (size_t)a * sizeof(*plain)) == 0,
          "the song did not go on where it was");

    apuif_init();
    apuif_init_sub();
    CHECK(!apuif_main_is_held(), "held at the start");

    /* An effect on SUB while MAIN is held */
    start_notes(APUIF_INSTANCE_MAIN);
    frame(buf);
    apuif_main_hold(1);
    start_notes(APUIF_INSTANCE_SUB);
    int loud = 0;
    for (int f = 0; f < 5; f++) {
        int p = peak(buf, frame(buf));
        if (p > loud) loud = p;
    }
    CHECK(loud > 0, "SUB was held too");
    apuif_main_hold(0);

    printf("apu_hold: %d passed, %d failed\n", s_pass, s_fail);
    return s_fail ? 1 : 0;
}
