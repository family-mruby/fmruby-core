/* The hand-written kernel of the M0 probe, on the data of speed.rb. */
#include "paot_kernels.h"
#include "speed_data.h"

static paot_val ary[7][N];
static paot_args a;
static int32_t stop_flag;

int hand_run(void)
{
    if (!a.n) {
        a.stop = &stop_flag;
        a.int_tt = 6;
        a.n = N;
        for (int i = 0; i < 7; i++) {
            a.ary[i].p = ary[i];
            a.ary[i].len = data_len[i];
            for (int j = 0; j < N; j++) {
                ary[i][j].lo = j < data_len[i] ? data[i][j] : 0;
                ary[i][j].hi = ary[i][j].lo >> 31;
                ary[i][j].tt = 6;
            }
        }
    }
    return paot_fft_ary(&a);
}

void hand_result(int32_t *re, int32_t *im)
{
    for (int i = 0; i < N; i++) { re[i] = ary[0][i].lo; im[i] = ary[1][i].lo; }
}
