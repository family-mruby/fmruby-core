/* See paot_kernels.h. No globals and no calls out: position independent. */
#include "paot_kernels.h"

/* A checked read / write of an Integer element, as int32. */
#define RD(dst, A, I) do { \
        int32_t i_ = (I); \
        if ((uint32_t)i_ >= (uint32_t)(A).len) return PAOT_RANGE; \
        const paot_val *v_ = &(A).p[i_]; \
        if (v_->tt != int_tt) return PAOT_TYPE; \
        int32_t lo_ = v_->lo; \
        if (v_->hi != (lo_ >> 31)) return PAOT_OVERFLOW; \
        (dst) = lo_; \
    } while (0)
#define WR(A, I, X) do { \
        int32_t i_ = (I); int32_t x_ = (X); \
        if ((uint32_t)i_ >= (uint32_t)(A).len) return PAOT_RANGE; \
        paot_val *v_ = &(A).p[i_]; \
        v_->lo = x_; v_->hi = x_ >> 31; v_->tt = int_tt; \
    } while (0)
#define ADD(d, a, b) do { if (__builtin_add_overflow((a), (b), &(d))) return PAOT_OVERFLOW; } while (0)
#define SUB(d, a, b) do { if (__builtin_sub_overflow((a), (b), &(d))) return PAOT_OVERFLOW; } while (0)
#define MUL(d, a, b) do { if (__builtin_mul_overflow((a), (b), &(d))) return PAOT_OVERFLOW; } while (0)
#define POLL() do { if (*a->stop) return PAOT_STOPPED; } while (0)

int32_t paot_nop(paot_args *a)
{
    (void)a;
    return PAOT_OK;
}

/* pos[i] += vel[i]; counts the ones that moved */
int32_t paot_advance(paot_args *a)
{
    const int32_t int_tt = a->int_tt, n = a->n;
    paot_ary pos = a->ary[0], vel = a->ary[1];
    int32_t moved = 0;
    for (int32_t i = 0; i < n; i++) {
        int32_t v, p;
        POLL();
        RD(v, vel, i);
        if (v != 0) {
            RD(p, pos, i);
            ADD(p, p, v);
            WR(pos, i, p);
            moved++;
        }
    }
    a->result = moved;
    return PAOT_OK;
}

/* fft_once_q15 of picoruby-fmrb-fft on plain int32 buffers, unchecked.
 * 0 re, 1 im, 2 cos, 3 sin, 4 window, 5 rev, 6 samples */
int32_t paot_fft_raw(paot_args *a)
{
    const int32_t n = a->n;
    int32_t *re = a->raw[0], *im = a->raw[1];
    const int32_t *co = a->raw[2], *si = a->raw[3], *win = a->raw[4];
    const int32_t *rev = a->raw[5], *in = a->raw[6];

    for (int32_t i = 0; i < n; i++) {
        re[rev[i]] = (in[i] * win[i]) >> 15;
        im[rev[i]] = 0;
    }
    for (int32_t len = 2; len <= n; len <<= 1) {
        int32_t half = len >> 1, step = n / len;
        for (int32_t i = 0; i < n; i += len) {
            int32_t k = 0;
            for (int32_t j = 0; j < half; j++) {
                int32_t wr = co[k], wi = si[k];
                int32_t x = i + j, y = x + half;
                int32_t rb = re[y], ib = im[y];
                int32_t tr = (rb * wr - ib * wi) >> 15;
                int32_t ti = (rb * wi + ib * wr) >> 15;
                int32_t ra = re[x], ia = im[x];
                re[y] = (ra - tr) >> 1;
                im[y] = (ia - ti) >> 1;
                re[x] = (ra + tr) >> 1;
                im[x] = (ia + ti) >> 1;
                k += step;
            }
        }
    }
    return PAOT_OK;
}

/* The same on Ruby arrays with every check the plan asks for: element range,
 * element type, int32 overflow, and the stop flag at each loop's back edge. */
int32_t paot_fft_ary(paot_args *a)
{
    const int32_t int_tt = a->int_tt, n = a->n;
    paot_ary re = a->ary[0], im = a->ary[1], co = a->ary[2], si = a->ary[3];
    paot_ary win = a->ary[4], rev = a->ary[5], in = a->ary[6];

    for (int32_t i = 0; i < n; i++) {
        int32_t r, s, w;
        POLL();
        RD(r, rev, i);
        RD(s, in, i);
        RD(w, win, i);
        MUL(s, s, w);
        WR(re, r, s >> 15);
        WR(im, r, 0);
    }
    for (int32_t len = 2; len <= n; len <<= 1) {
        int32_t half = len >> 1, step = n / len;
        POLL();
        for (int32_t i = 0; i < n; i += len) {
            int32_t k = 0;
            POLL();
            for (int32_t j = 0; j < half; j++) {
                int32_t wr, wi, x, y, rb, ib, ra, ia, tr, ti, p, q;
                POLL();
                RD(wr, co, k);
                RD(wi, si, k);
                ADD(x, i, j);
                ADD(y, x, half);
                RD(rb, re, y);
                RD(ib, im, y);
                MUL(p, rb, wr); MUL(q, ib, wi); SUB(tr, p, q); tr >>= 15;
                MUL(p, rb, wi); MUL(q, ib, wr); ADD(ti, p, q); ti >>= 15;
                RD(ra, re, x);
                RD(ia, im, x);
                SUB(p, ra, tr); WR(re, y, p >> 1);
                SUB(p, ia, ti); WR(im, y, p >> 1);
                ADD(p, ra, tr); WR(re, x, p >> 1);
                ADD(p, ia, ti); WR(im, x, p >> 1);
                ADD(k, k, step);
            }
        }
    }
    return PAOT_OK;
}
