/*
 * The marked methods of solids.rb written by hand in C, on the Ruby arrays in
 * place, with the checks PicoAOT has: the range and the type of each element,
 * what does not fit 32 bits, and a stop flag at the end of each loop's turn.
 * Module HandChecked: put_arm and paint. hand_apply.rb puts it in the firmware.
 *
 * An index is a uint32_t: a sum that leaves the 32 bits, or is negative, is
 * then past the end of any array, and past_end sorts it out. Products are
 * checked.
 */
#include <math.h>
#include <stdbool.h>

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/variable.h>

#include "hand_tables.h"

#define UNLIKELY(x) __builtin_expect(!!(x), 0)
#define COLD __attribute__((noinline, cold))

typedef struct {
    mrb_value *p;
    uint32_t len;
} ary;

typedef struct {
    mrb_state *mrb;
    ary c, s, f, m, v, h, eye, sun;                          /* floats */
    ary kind, x, y, edge, wait, over, order, shades, tri, tint; /* integers */
    int32_t n, k, w, tall;
    float focal;
} solids;

static volatile uint8_t s_stop;     /* what a forced end would set */
static int64_t s_times[2];          /* us: getting the arrays, the calculation */

/* ---- the checks ----------------------------------------------------------- */

static COLD _Noreturn void stopped(solids *s)
{
    mrb_state *mrb = s->mrb;
    mrb_raise(mrb, E_RUNTIME_ERROR, "stopped");
}

static COLD _Noreturn void too_big(solids *s)
{
    mrb_state *mrb = s->mrb;
    mrb_raise(mrb, E_RANGE_ERROR, "does not fit int32");
}

/* A negative index counts from the end, as in Ruby. */
static COLD uint32_t past_end(solids *s, const ary *a, uint32_t i)
{
    mrb_state *mrb = s->mrb;
    if ((int32_t)i >= 0 || i + a->len >= a->len) mrb_raise(mrb, E_INDEX_ERROR, "out of the array");
    return i + a->len;
}

static COLD float other_float(solids *s, mrb_value v)
{
    mrb_state *mrb = s->mrb;
    if (!mrb_integer_p(v)) mrb_raise(mrb, E_TYPE_ERROR, "not a number");
    return (float)mrb_integer(v);
}

static COLD _Noreturn void not_int(solids *s)
{
    mrb_state *mrb = s->mrb;
    mrb_raise(mrb, E_TYPE_ERROR, "not an integer");
}

static inline void poll(solids *s)
{
    if (UNLIKELY(s_stop)) stopped(s);
}

static inline uint32_t in(solids *s, const ary *a, uint32_t i)
{
    return UNLIKELY(i >= a->len) ? past_end(s, a, i) : i;
}

static inline float getf(solids *s, const ary *a, uint32_t i)
{
    const mrb_value *v = &a->p[in(s, a, i)];
    if (UNLIKELY(!mrb_float_p(*v))) return other_float(s, *v);
    return (float)mrb_float(*v);
}

static inline void setf(solids *s, ary *a, uint32_t i, float x)
{
    SET_FLOAT_VALUE(s->mrb, a->p[in(s, a, i)], x);
}

static inline int32_t geti(solids *s, const ary *a, uint32_t i)
{
    const mrb_value *v = &a->p[in(s, a, i)];
    if (UNLIKELY(!mrb_integer_p(*v))) not_int(s);
    mrb_int x = mrb_integer(*v);
    if (UNLIKELY(x != (int32_t)x)) too_big(s);
    return (int32_t)x;
}

static inline void seti(solids *s, ary *a, uint32_t i, int32_t x)
{
    SET_INT_VALUE(s->mrb, a->p[in(s, a, i)], x);
}

/* An element of a constant array. */
#define AT(table, i) (table[at(s, (i), sizeof(table) / sizeof(table[0]))])
static inline uint32_t at(solids *s, uint32_t i, uint32_t len)
{
    const ary a = { NULL, len };
    return in(s, &a, i);
}

static inline int32_t add(solids *s, int32_t a, int32_t b)
{
    int32_t r;
    if (UNLIKELY(__builtin_add_overflow(a, b, &r))) too_big(s);
    return r;
}

static inline int32_t sub(solids *s, int32_t a, int32_t b)
{
    int32_t r;
    if (UNLIKELY(__builtin_sub_overflow(a, b, &r))) too_big(s);
    return r;
}

static inline int32_t mul(solids *s, int32_t a, int32_t b)
{
    int32_t r;
    if (UNLIKELY(__builtin_mul_overflow(a, b, &r))) too_big(s);
    return r;
}

static inline int32_t to_i(solids *s, float x)
{
    if (UNLIKELY(!(x > -2147483648.0f && x < 2147483648.0f))) too_big(s);
    return (int32_t)x;
}

/* ---- where the parts are --------------------------------------------------- */

static void chain(solids *s)
{
    for (uint32_t i = 0; i < 6; i++) {
        uint32_t p = 12 * i;
        float c = getf(s, &s->c, i), n = getf(s, &s->s, i);
        for (uint32_t j = 0; j < 3; j++) {
            float a = getf(s, &s->f, p + 3 + j);
            float b = getf(s, &s->f, p + 6 + j);
            float d = getf(s, &s->f, p + 9 + j);
            float x = a * AT(PLACES, p + 3) + b * AT(PLACES, p + 4) + d * AT(PLACES, p + 5);
            float y = a * AT(PLACES, p + 6) + b * AT(PLACES, p + 7) + d * AT(PLACES, p + 8);
            setf(s, &s->f, p + 12 + j,
                 getf(s, &s->f, p + j) + a * AT(PLACES, p) + b * AT(PLACES, p + 1) + d * AT(PLACES, p + 2));
            setf(s, &s->f, p + 15 + j, x * c + y * n);
            setf(s, &s->f, p + 18 + j, y * c - x * n);
            setf(s, &s->f, p + 21 + j, a * AT(PLACES, p + 9) + b * AT(PLACES, p + 10) + d * AT(PLACES, p + 11));
            poll(s);
        }
        poll(s);
    }
    for (uint32_t j = 0; j < 3; j++) {
        float y = getf(s, &s->f, 78 + j), z = getf(s, &s->f, 81 + j);
        setf(s, &s->f, 84 + j, getf(s, &s->f, 72 + j) + z * GRIP_OUT);
        setf(s, &s->f, 87 + j, getf(s, &s->f, 75 + j));
        setf(s, &s->f, 90 + j, y * GRIP_C + z * GRIP_S);
        setf(s, &s->f, 93 + j, z * GRIP_C - y * GRIP_S);
        poll(s);
    }
}

static void put(solids *s, int32_t part, int32_t frame, float x, float y, float z)
{
    uint32_t p = mul(s, 12, part), k = mul(s, 12, frame);
    for (uint32_t j = 0; j < 3; j++) {
        float a = getf(s, &s->f, k + 3 + j);
        float b = getf(s, &s->f, k + 6 + j);
        float c = getf(s, &s->f, k + 9 + j);
        setf(s, &s->m, p + j, getf(s, &s->f, k + j) + a * x + b * y + c * z);
        setf(s, &s->m, p + 3 + j, a);
        setf(s, &s->m, p + 6 + j, b);
        setf(s, &s->m, p + 9 + j, c);
        poll(s);
    }
}

static void turn(solids *s, int32_t part, float c, float n)
{
    uint32_t p = (uint32_t)mul(s, 12, part) + 3;
    for (uint32_t j = 0; j < 3; j++) {
        float a = getf(s, &s->m, p + j), b = getf(s, &s->m, p + 3 + j);
        setf(s, &s->m, p + j, a * c + b * n);
        setf(s, &s->m, p + 3 + j, b * c - a * n);
        poll(s);
    }
}

static void put_arm(solids *s, float gc, float gs, float lc, float ls)
{
    chain(s);
    for (uint32_t part = 0; part < 8; part++) {
        uint32_t k = 3 * part;
        put(s, part, AT(FRAMES, part), AT(MIDDLES, k), AT(MIDDLES, k + 1), AT(MIDDLES, k + 2));
        poll(s);
    }
    put(s, 8, 7, -12.0f - 13.5f * gc - 8.0f * gs, 5.0f - 13.5f * gs + 8.0f * gc, -5.0f);
    put(s, 9, 7, 12.0f + 13.5f * gc + 8.0f * gs, 5.0f - 13.5f * gs + 8.0f * gc, -5.0f);
    turn(s, 8, lc, ls);
    turn(s, 9, lc, -ls);
    put(s, 10, 7, 2.23f - 27.0f * gc - 16.0f * gs, 33.0f - 27.0f * gs + 16.0f * gc, -8.2f);
    put(s, 11, 7, -3.44f + 27.0f * gc + 16.0f * gs, 33.0f - 27.0f * gs + 16.0f * gc, -8.2f);
}

/* ---- how they are seen ----------------------------------------------------- */

static void see(solids *s, int32_t part)
{
    uint32_t p = mul(s, 12, part);
    for (uint32_t i = 0; i < 3; i++) {
        float a = getf(s, &s->eye, 3 * i);
        float b = getf(s, &s->eye, 3 * i + 1);
        float c = getf(s, &s->eye, 3 * i + 2);
        setf(s, &s->v, p + i, a * getf(s, &s->m, p) + b * getf(s, &s->m, p + 1) + c * getf(s, &s->m, p + 2)
                              + getf(s, &s->eye, 9 + i));
        setf(s, &s->v, p + 3 + i, a * getf(s, &s->m, p + 3) + b * getf(s, &s->m, p + 4) + c * getf(s, &s->m, p + 5));
        setf(s, &s->v, p + 6 + i, a * getf(s, &s->m, p + 6) + b * getf(s, &s->m, p + 7) + c * getf(s, &s->m, p + 8));
        setf(s, &s->v, p + 9 + i, a * getf(s, &s->m, p + 9) + b * getf(s, &s->m, p + 10) + c * getf(s, &s->m, p + 11));
        poll(s);
    }
}

static void corner(solids *s, int32_t part, int32_t i, float x, float y, float z)
{
    uint32_t p = mul(s, 12, part), q = mul(s, 16, part), e = mul(s, 4, part);
    const ary *v = &s->v;
    float k = s->focal / (getf(s, v, p + 2) + getf(s, v, p + 5) * x + getf(s, v, p + 8) * y + getf(s, v, p + 11) * z);
    float right = getf(s, v, p) + getf(s, v, p + 3) * x + getf(s, v, p + 6) * y + getf(s, v, p + 9) * z;
    float up = getf(s, v, p + 1) + getf(s, v, p + 4) * x + getf(s, v, p + 7) * y + getf(s, v, p + 10) * z;
    /* 1000 more and less: to_i cuts toward 0 */
    int32_t sx = add(s, sub(s, to_i(s, right * k + 1000.5f), 1000), s->w >> 1);
    int32_t sy = sub(s, add(s, s->tall >> 1, 1000), to_i(s, up * k + 1000.5f));
    seti(s, &s->x, q + i, sx);
    seti(s, &s->y, q + i, sy);
    if (sx < geti(s, &s->edge, e)) seti(s, &s->edge, e, sx);
    if (sy < geti(s, &s->edge, e + 1)) seti(s, &s->edge, e + 1, sy);
    if (sx > geti(s, &s->edge, e + 2)) seti(s, &s->edge, e + 2, sx);
    if (sy > geti(s, &s->edge, e + 3)) seti(s, &s->edge, e + 3, sy);
}

static void corners(solids *s, int32_t part)
{
    uint32_t e = mul(s, 4, part), h = mul(s, 3, part);
    seti(s, &s->edge, e, 100000);
    seti(s, &s->edge, e + 1, 100000);
    seti(s, &s->edge, e + 2, -100000);
    seti(s, &s->edge, e + 3, -100000);
    float hx = getf(s, &s->h, h), hy = getf(s, &s->h, h + 1), hz = getf(s, &s->h, h + 2);
    int32_t kind = geti(s, &s->kind, part);
    if (kind == BOX) {
        for (int32_t i = 0; i < 8; i++) {
            corner(s, part, i, i & 1 ? hx : -hx, i & 2 ? hy : -hy, i & 4 ? hz : -hz);
            poll(s);
        }
    } else if (kind == POST) {
        for (int32_t i = 0; i < 8; i++) {
            corner(s, part, i, AT(RIM_X, i) * hx, AT(RIM_Y, i) * hx, -hz);
            corner(s, part, i + 8, AT(RIM_X, i) * hx, AT(RIM_Y, i) * hx, hz);
            poll(s);
        }
    } else {
        /* the middle and the radius */
        corner(s, part, 0, 0.0f, 0.0f, 0.0f);
        int32_t r = to_i(s, hx * s->focal / getf(s, &s->v, (uint32_t)mul(s, 12, part) + 2) + 0.5f);
        seti(s, &s->x, (uint32_t)mul(s, 16, part) + 1, r);
        seti(s, &s->edge, e, sub(s, geti(s, &s->edge, e), r));
        seti(s, &s->edge, e + 1, sub(s, geti(s, &s->edge, e + 1), r));
        seti(s, &s->edge, e + 2, add(s, geti(s, &s->edge, e + 2), r));
        seti(s, &s->edge, e + 3, add(s, geti(s, &s->edge, e + 3), r));
    }
}

static bool overlap(solids *s, int32_t part_a, int32_t part_b)
{
    uint32_t a = mul(s, part_a, 4), b = mul(s, part_b, 4);
    const ary *e = &s->edge;
    return geti(s, e, a) <= geti(s, e, b + 2) && geti(s, e, b) <= geti(s, e, a + 2)
        && geti(s, e, a + 1) <= geti(s, e, b + 3) && geti(s, e, b + 1) <= geti(s, e, a + 3);
}

/* How far a part goes from its middle in a direction. */
static float reach(solids *s, int32_t part, float x, float y, float z)
{
    uint32_t p = mul(s, 12, part), h = mul(s, 3, part);
    float r = 0.0f;
    for (uint32_t j = 0; j < 3; j++) {
        uint32_t k = p + 3 + 3 * j;
        r += fabsf(getf(s, &s->v, k) * x + getf(s, &s->v, k + 1) * y + getf(s, &s->v, k + 2) * z)
             * getf(s, &s->h, h + j);
        poll(s);
    }
    return r;
}

/* 1 when a is in front of b, -1 when it is behind. */
static int32_t front(solids *s, int32_t a, int32_t b)
{
    float gap = -1000000.0f;
    int32_t side = 1;
    const ary *v = &s->v;
    for (uint32_t i = 0; i < 6; i++) {
        int32_t p = i < 3 ? a : b, q = i < 3 ? b : a;
        uint32_t j = i % 3;
        uint32_t pv = mul(s, 12, p), qv = mul(s, 12, q), k = pv + 3 + 3 * j;
        float x = getf(s, v, k), y = getf(s, v, k + 1), z = getf(s, v, k + 2);
        float mid = getf(s, v, pv) * x + getf(s, v, pv + 1) * y + getf(s, v, pv + 2) * z;
        float d = getf(s, v, qv) * x + getf(s, v, qv + 1) * y + getf(s, v, qv + 2) * z - mid;
        float sign = d < 0.0f ? -1.0f : 1.0f;
        float half = getf(s, &s->h, (uint32_t)mul(s, 3, p) + j);
        float apart = d * sign - half - reach(s, q, x, y, z);
        if (apart > gap) {
            gap = apart;
            /* the eye is at 0: is it beyond the plane, where q is? */
            bool eye_at_q = -mid * sign - half - apart / 2.0f > 0.0f;
            side = eye_at_q == (i < 3) ? -1 : 1;
        }
        poll(s);
    }
    return side;
}

/* order: the farthest first. wait: how many are behind a part, not drawn yet. */
static void sort_parts(solids *s)
{
    int32_t n = s->n;
    for (int32_t i = 0; i < n; i++) {
        seti(s, &s->wait, i, 0);
        poll(s);
    }
    for (int32_t i = 0; i < n; i++) {
        for (int32_t j = i + 1; j < n; j++) {
            int32_t o = overlap(s, i, j) ? front(s, i, j) : 0;
            seti(s, &s->over, (uint32_t)mul(s, i, n) + j, o);
            seti(s, &s->over, (uint32_t)mul(s, j, n) + i, -o);
            if (o > 0) seti(s, &s->wait, i, add(s, geti(s, &s->wait, i), 1));
            else if (o < 0) seti(s, &s->wait, j, add(s, geti(s, &s->wait, j), 1));
            poll(s);
        }
        poll(s);
    }
    for (int32_t k = 0; k < n; k++) {
        /* Of those that nothing is behind of, the farthest; else of all. */
        int32_t best = -1;
        bool free = false;
        for (int32_t i = 0; i < n; i++) {
            int32_t w = geti(s, &s->wait, i);
            if (w >= 0) {
                if (best < 0 || (w == 0 && !free)
                    || ((w == 0) == free && getf(s, &s->v, (uint32_t)mul(s, 12, i) + 2)
                                            > getf(s, &s->v, (uint32_t)mul(s, 12, best) + 2))) {
                    best = i;
                    free = w == 0;
                }
            }
            poll(s);
        }
        seti(s, &s->order, k, best);
        seti(s, &s->wait, best, -1);
        for (int32_t i = 0; i < n; i++) {
            int32_t w = geti(s, &s->wait, i);
            if (w > 0 && geti(s, &s->over, (uint32_t)mul(s, i, n) + best) > 0) seti(s, &s->wait, i, w - 1);
            poll(s);
        }
        poll(s);
    }
}

/* Which of its four colors a face has that looks this way. */
static int32_t shade(solids *s, int32_t part, float x, float y, float z)
{
    float l = x * getf(s, &s->sun, 0) + y * getf(s, &s->sun, 1) + z * getf(s, &s->sun, 2);
    return geti(s, &s->shades, (uint32_t)mul(s, 4, part) + (l > 0.65f ? 3 : l > 0.3f ? 2 : l > -0.1f ? 1 : 0));
}

static void three(solids *s, uint32_t a, uint32_t b, uint32_t c, int32_t color)
{
    uint32_t t = mul(s, 6, s->k);
    seti(s, &s->tri, t, geti(s, &s->x, a));
    seti(s, &s->tri, t + 1, geti(s, &s->y, a));
    seti(s, &s->tri, t + 2, geti(s, &s->x, b));
    seti(s, &s->tri, t + 3, geti(s, &s->y, b));
    seti(s, &s->tri, t + 4, geti(s, &s->x, c));
    seti(s, &s->tri, t + 5, geti(s, &s->y, c));
    seti(s, &s->tint, s->k, color);
    s->k = add(s, s->k, 1);
}

static void four(solids *s, uint32_t a, uint32_t b, uint32_t c, uint32_t d, int32_t color)
{
    three(s, a, b, c, color);
    three(s, a, c, d, color);
}

static void face(solids *s, uint32_t q, uint32_t f, int32_t color)
{
    four(s, q + AT(FACES, f), q + AT(FACES, f + 1), q + AT(FACES, f + 2), q + AT(FACES, f + 3), color);
}

static void show_box(solids *s, int32_t part)
{
    uint32_t p = mul(s, 12, part), q = mul(s, 16, part), h = mul(s, 3, part);
    const ary *v = &s->v;
    for (uint32_t j = 0; j < 3; j++) {
        uint32_t k = p + 3 + 3 * j;
        float x = getf(s, v, k), y = getf(s, v, k + 1), z = getf(s, v, k + 2);
        float mid = getf(s, v, p) * x + getf(s, v, p + 1) * y + getf(s, v, p + 2) * z;
        float half = getf(s, &s->h, h + j);
        if (mid < -half) face(s, q, 8 * j, shade(s, part, x, y, z));
        else if (mid > half) face(s, q, 8 * j + 4, shade(s, part, -x, -y, -z));
        poll(s);
    }
}

static void cap(solids *s, uint32_t q, int32_t color)
{
    four(s, q, q + 1, q + 2, q + 3, color);
    four(s, q, q + 3, q + 4, q + 5, color);
    four(s, q, q + 5, q + 6, q + 7, color);
}

static void show_post(solids *s, int32_t part)
{
    uint32_t p = mul(s, 12, part), q = mul(s, 16, part), h = mul(s, 3, part);
    const ary *v = &s->v;
    /* its middle along its own axes, seen from the eye */
    float ax = getf(s, v, p) * getf(s, v, p + 3) + getf(s, v, p + 1) * getf(s, v, p + 4) + getf(s, v, p + 2) * getf(s, v, p + 5);
    float ay = getf(s, v, p) * getf(s, v, p + 6) + getf(s, v, p + 1) * getf(s, v, p + 7) + getf(s, v, p + 2) * getf(s, v, p + 8);
    float az = getf(s, v, p) * getf(s, v, p + 9) + getf(s, v, p + 1) * getf(s, v, p + 10) + getf(s, v, p + 2) * getf(s, v, p + 11);
    float half = getf(s, &s->h, h + 2);
    float r = getf(s, &s->h, h) * 0.9238795f;
    for (uint32_t i = 0; i < 8; i++) {
        /* side i is between the corners i - 1 and i */
        float sx = AT(SIDE_X, i), sy = AT(SIDE_Y, i);
        if (ax * sx + ay * sy < -r) {
            float x = getf(s, v, p + 3) * sx + getf(s, v, p + 6) * sy;
            float y = getf(s, v, p + 4) * sx + getf(s, v, p + 7) * sy;
            float z = getf(s, v, p + 5) * sx + getf(s, v, p + 8) * sy;
            uint32_t l = (i + 7) & 7;
            four(s, q + l, q + i, q + i + 8, q + l + 8, shade(s, part, x, y, z));
        }
        poll(s);
    }
    if (az < -half)
        cap(s, q + 8, shade(s, part, getf(s, v, p + 9), getf(s, v, p + 10), getf(s, v, p + 11)));
    else if (az > half)
        cap(s, q, shade(s, part, -getf(s, v, p + 9), -getf(s, v, p + 10), -getf(s, v, p + 11)));
}

/* A ball is a circle: its middle and its radius, the color as -1 - color. */
static void show_ball(solids *s, int32_t part)
{
    uint32_t q = mul(s, 16, part);
    three(s, q, q, q, sub(s, -1, geti(s, &s->shades, (uint32_t)mul(s, 4, part) + 2)));
    seti(s, &s->tri, (uint32_t)mul(s, 6, s->k) - 4, geti(s, &s->x, q + 1));
}

static int32_t paint(solids *s)
{
    for (int32_t i = 0; i < s->n; i++) {
        see(s, i);
        corners(s, i);
        poll(s);
    }
    sort_parts(s);
    s->k = 0;
    for (int32_t i = 0; i < s->n; i++) {
        int32_t p = geti(s, &s->order, i);
        uint32_t e = mul(s, 4, p);
        if (geti(s, &s->edge, e + 2) >= 0 && geti(s, &s->edge, e) < s->w
            && geti(s, &s->edge, e + 3) >= 0 && geti(s, &s->edge, e + 1) < s->tall) {
            int32_t kind = geti(s, &s->kind, p);
            if (kind == BOX) show_box(s, p);
            else if (kind == POST) show_post(s, p);
            else show_ball(s, p);
        }
        poll(s);
    }
    return s->k;
}

/* ---- from and to Ruby ------------------------------------------------------ */

static ary take(mrb_state *mrb, mrb_value self, const char *name, bool writes)
{
    mrb_value v = mrb_iv_get(mrb, self, mrb_intern_cstr(mrb, name));
    if (!mrb_array_p(v)) mrb_raisef(mrb, E_TYPE_ERROR, "%s is not an Array", name);
    if (writes) mrb_ary_modify(mrb, mrb_ary_ptr(v));
    ary a = { RARRAY_PTR(v), (uint32_t)RARRAY_LEN(v) };
    return a;
}

static int32_t take_int(mrb_state *mrb, mrb_value self, const char *name)
{
    mrb_value v = mrb_iv_get(mrb, self, mrb_intern_cstr(mrb, name));
    if (!mrb_integer_p(v)) mrb_raisef(mrb, E_TYPE_ERROR, "%s is not an integer", name);
    if (mrb_integer(v) != (int32_t)mrb_integer(v)) mrb_raisef(mrb, E_RANGE_ERROR, "%s does not fit int32", name);
    return (int32_t)mrb_integer(v);
}

static mrb_value rb_put_arm(mrb_state *mrb, mrb_value self)
{
    mrb_float gc, gs, lc, ls;
    mrb_get_args(mrb, "ffff", &gc, &gs, &lc, &ls);
    int64_t t0 = now_us();
    solids s = { .mrb = mrb };
    s.c = take(mrb, self, "@c", false);
    s.s = take(mrb, self, "@s", false);
    s.f = take(mrb, self, "@f", true);
    s.m = take(mrb, self, "@m", true);
    int64_t t1 = now_us();
    put_arm(&s, (float)gc, (float)gs, (float)lc, (float)ls);
    s_times[0] = t1 - t0;
    s_times[1] = now_us() - t1;
    return mrb_nil_value();
}

static mrb_value rb_paint(mrb_state *mrb, mrb_value self)
{
    int64_t t0 = now_us();
    solids s = { .mrb = mrb };
    s.m = take(mrb, self, "@m", false);
    s.v = take(mrb, self, "@v", true);
    s.h = take(mrb, self, "@h", false);
    s.eye = take(mrb, self, "@eye", false);
    s.sun = take(mrb, self, "@sun", false);
    s.kind = take(mrb, self, "@kind", false);
    s.x = take(mrb, self, "@x", true);
    s.y = take(mrb, self, "@y", true);
    s.edge = take(mrb, self, "@edge", true);
    s.wait = take(mrb, self, "@wait", true);
    s.over = take(mrb, self, "@over", true);
    s.order = take(mrb, self, "@order", true);
    s.shades = take(mrb, self, "@shades", false);
    s.tri = take(mrb, self, "@tri", true);
    s.tint = take(mrb, self, "@tint", true);
    s.n = take_int(mrb, self, "@n");
    s.w = take_int(mrb, self, "@w");
    s.tall = take_int(mrb, self, "@tall");
    s.focal = (float)mrb_as_float(mrb, mrb_iv_get(mrb, self, mrb_intern_lit(mrb, "@focal")));
    int64_t t1 = now_us();
    int32_t k = paint(&s);
    int64_t t2 = now_us();
    mrb_iv_set(mrb, self, mrb_intern_lit(mrb, "@k"), mrb_int_value(mrb, k));
    s_times[0] += t1 - t0;
    s_times[1] += t2 - t1;
    return mrb_int_value(mrb, k);
}

/* times -> [getting the arrays, the calculation], us, of the last put_arm and
 * the paint after it */
static mrb_value rb_times(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value r[2] = { mrb_int_value(mrb, s_times[0]), mrb_int_value(mrb, s_times[1]) };
    return mrb_ary_new_from_values(mrb, 2, r);
}

void hand_checked_init(mrb_state *mrb)
{
    struct RClass *m = mrb_define_module(mrb, "HandChecked");
    mrb_define_method(mrb, m, "put_arm", rb_put_arm, MRB_ARGS_REQ(4));
    mrb_define_method(mrb, m, "paint", rb_paint, MRB_ARGS_NONE());
    mrb_define_method(mrb, m, "times", rb_times, MRB_ARGS_NONE());
}
