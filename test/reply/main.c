// fmrb_reply.c: answers in time, too late, and at the very moment the waiter
// gives up. ASan and LSan watch the blocks (test/reply/run.rb).
#include <stdatomic.h>
#include <stdio.h>
#include <unistd.h>

#include "fmrb_reply.h"

typedef struct {
    fmrb_reply_t reply;
    int delay_us;
    int value;
} answer_t;

static atomic_int g_unclaimed;
static int g_failed;

static void check(const char *what, int got, int want)
{
    printf("  %s %s", got == want ? "ok  " : "FAIL", what);
    if (got != want) { printf(": got %d, want %d", got, want); g_failed++; }
    printf("\n");
}

static void *answerer(void *arg)
{
    answer_t *a = arg;
    if (a->delay_us > 0) usleep((useconds_t)a->delay_us);
    a->value = 42;                       // the late write that used to crash
    if (!fmrb_reply_done(a)) atomic_fetch_add(&g_unclaimed, 1);
    return NULL;
}

// Returns the value, or -1 when it was too late.
static int ask(int delay_us, uint32_t wait_ms)
{
    answer_t *a = fmrb_reply_new(sizeof(*a));
    a->delay_us = delay_us;
    pthread_t t;
    pthread_create(&t, NULL, answerer, a);
    int v = -1;
    if (fmrb_reply_wait(a, wait_ms)) {
        v = a->value;
        fmrb_reply_discard(a);
    }
    pthread_join(t, NULL);
    return v;
}

static void *many(void *arg)
{
    int *counts = arg;                   // in time, late, wrong
    for (int i = 0; i < 1500; i++) {
        int v = ask(900 + (i % 9) * 50, 1);
        counts[v == 42 ? 0 : v == -1 ? 1 : 2]++;
    }
    return NULL;
}

int main(void)
{
    check("an answer in time", ask(0, 1000), 42);
    check("waiting for ever", ask(2000, UINT32_MAX), 42);
    check("claimed so far", atomic_load(&g_unclaimed), 0);
    check("an answer too late", ask(30000, 1), -1);
    check("the answering side is told", atomic_load(&g_unclaimed), 1);

    answer_t *a = fmrb_reply_new(sizeof(*a));
    check("not abandoned at first", fmrb_reply_abandoned(a), 0);
    check("nobody answers", fmrb_reply_wait(a, 1), 0);
    check("abandoned after", fmrb_reply_abandoned(a), 1);
    check("done frees it", fmrb_reply_done(a), 0);
    fmrb_reply_discard(fmrb_reply_new(sizeof(*a)));   // never handed over

    atomic_store(&g_unclaimed, 0);
    enum { N = 8 };
    pthread_t t[N];
    int counts[N][3] = {{0}};
    int in_time = 0, late = 0, wrong = 0;
    for (int i = 0; i < N; i++) pthread_create(&t[i], NULL, many, counts[i]);
    for (int i = 0; i < N; i++) {
        pthread_join(t[i], NULL);
        in_time += counts[i][0];
        late += counts[i][1];
        wrong += counts[i][2];
    }
    printf("  at the limit: %d in time, %d late\n", in_time, late);
    check("no other value", wrong, 0);
    check("late on one side is late on the other", atomic_load(&g_unclaimed), late);
    check("both happened", in_time > 0 && late > 0, 1);
    printf(g_failed ? "reply: %d failed\n" : "reply: ok\n", g_failed);
    return g_failed ? 1 : 0;
}
