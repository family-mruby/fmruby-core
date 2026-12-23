/* Times the generated FftCoreQ15#forward; speed_hand.c times the same work
 * written by hand. The data comes from speed.rb. */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "paot_rt.h"
#include "speed_data.h"

extern const paot_unit_desc paot_unit;
int hand_run(void);
void hand_result(int32_t *re, int32_t *im);

static paot_val ary[7][N];
static uint8_t stop_flag;

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e6 + (double)t.tv_nsec / 1e3;
}

int main(void)
{
    const paot_class_desc *k = NULL;
    const paot_method_desc *m = NULL;
    for (int i = 0; i < paot_unit.nclasses; i++) {
        k = &paot_unit.classes[i];
        for (int j = 0; j < k->nmethods; j++)
            if (!strcmp(k->methods[j].name, "forward")) { m = &k->methods[j]; goto found; }
    }
    return 2;
found:;
    static const char *const names[] = { "@re", "@im", "@cos", "@sin", "@window", "@rev", "@samples" };
    paot_slot iv[16];
    memset(iv, 0, sizeof iv);
    for (int a = 0; a < 7; a++)
        for (int i = 0; i < N; i++) { ary[a][i].v.i = i < data_len[a] ? data[a][i] : 0; ary[a][i].tt = PAOT_TT_INTEGER; }
    for (int i = 0; i < k->nivars; i++) {
        if (!strcmp(k->ivars[i].name, "@n")) iv[i].i = N;
        for (int a = 0; a < 7; a++)
            if (!strcmp(k->ivars[i].name, names[a])) { iv[i].b.p = ary[a]; iv[i].b.len = data_len[a]; }
    }
    paot_ctx c;
    memset(&c, 0, sizeof c);
    c.stop = &stop_flag;
    c.fns = paot_functions();
    c.iv = iv;

    double gen = 1e18, hand = 1e18;
    for (int round = 0; round < 200; round++) {
        double t = now();
        for (int i = 0; i < 20; i++) if (m->entry(&c, NULL) != PAOT_DONE) return 3;
        double u = now();
        for (int i = 0; i < 20; i++) if (hand_run()) return 4;
        double v = now();
        if (u - t < gen) gen = u - t;
        if (v - u < hand) hand = v - u;
    }
    int32_t re[N], im[N];
    hand_result(re, im);
    for (int i = 0; i < N; i++) if (ary[0][i].v.i != re[i] || ary[1][i].v.i != im[i]) return 5;
    printf("%.2f %.2f\n", gen / 20, hand / 20);
    return 0;
}
