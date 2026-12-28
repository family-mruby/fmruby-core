/*
 * The marked methods of solids.rb written by hand in C on packed arrays of
 * float and int32_t, with no checks in the calculation: about as fast as it
 * can get without another way of calculating. Module HandPacked: put_arm and
 * paint. What they need is copied from the Ruby arrays before and what others
 * read is copied back after; times tells the three apart.
 */
#include <math.h>
#include <stdbool.h>
#include <string.h>

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/data.h>
#include <mruby/variable.h>

#include "hand_tables.h"

typedef struct {
    int32_t n, k, w, tall;
    float focal;
    float c[6], s[6], f[12 * 8], eye[12], sun[3];
    /* n parts */
    float *m, *v, *h;
    int32_t *kind, *x, *y, *edge, *wait, *over, *order, *shades, *tri, *tint;
} solids;

static int64_t s_times[3];          /* us: copying in, the calculation, copying out */

/* ---- where the parts are --------------------------------------------------- */

static void chain(solids *s)
{
    for (int i = 0; i < 6; i++) {
        const float *pl = &PLACES[12 * i];
        float *f = &s->f[12 * i];
        float c = s->c[i], n = s->s[i];
        for (int j = 0; j < 3; j++) {
            float a = f[3 + j], b = f[6 + j], d = f[9 + j];
            float x = a * pl[3] + b * pl[4] + d * pl[5];
            float y = a * pl[6] + b * pl[7] + d * pl[8];
            f[12 + j] = f[j] + a * pl[0] + b * pl[1] + d * pl[2];
            f[15 + j] = x * c + y * n;
            f[18 + j] = y * c - x * n;
            f[21 + j] = a * pl[9] + b * pl[10] + d * pl[11];
        }
    }
    float *f = s->f;
    for (int j = 0; j < 3; j++) {
        float y = f[78 + j], z = f[81 + j];
        f[84 + j] = f[72 + j] + z * GRIP_OUT;
        f[87 + j] = f[75 + j];
        f[90 + j] = y * GRIP_C + z * GRIP_S;
        f[93 + j] = z * GRIP_C - y * GRIP_S;
    }
}

static void put(solids *s, int part, int frame, float x, float y, float z)
{
    float *m = &s->m[12 * part];
    const float *f = &s->f[12 * frame];
    for (int j = 0; j < 3; j++) {
        float a = f[3 + j], b = f[6 + j], c = f[9 + j];
        m[j] = f[j] + a * x + b * y + c * z;
        m[3 + j] = a;
        m[6 + j] = b;
        m[9 + j] = c;
    }
}

static void turn(solids *s, int part, float c, float n)
{
    float *m = &s->m[12 * part + 3];
    for (int j = 0; j < 3; j++) {
        float a = m[j], b = m[3 + j];
        m[j] = a * c + b * n;
        m[3 + j] = b * c - a * n;
    }
}

static void put_arm(solids *s, float gc, float gs, float lc, float ls)
{
    chain(s);
    for (int part = 0; part < 8; part++) {
        const float *at = &MIDDLES[3 * part];
        put(s, part, FRAMES[part], at[0], at[1], at[2]);
    }
    put(s, 8, 7, -12.0f - 13.5f * gc - 8.0f * gs, 5.0f - 13.5f * gs + 8.0f * gc, -5.0f);
    put(s, 9, 7, 12.0f + 13.5f * gc + 8.0f * gs, 5.0f - 13.5f * gs + 8.0f * gc, -5.0f);
    turn(s, 8, lc, ls);
    turn(s, 9, lc, -ls);
    put(s, 10, 7, 2.23f - 27.0f * gc - 16.0f * gs, 33.0f - 27.0f * gs + 16.0f * gc, -8.2f);
    put(s, 11, 7, -3.44f + 27.0f * gc + 16.0f * gs, 33.0f - 27.0f * gs + 16.0f * gc, -8.2f);
}

/* ---- how they are seen ----------------------------------------------------- */

static void see(solids *s, int part)
{
    const float *m = &s->m[12 * part];
    float *v = &s->v[12 * part];
    for (int i = 0; i < 3; i++) {
        float a = s->eye[3 * i], b = s->eye[3 * i + 1], c = s->eye[3 * i + 2];
        v[i] = a * m[0] + b * m[1] + c * m[2] + s->eye[9 + i];
        v[3 + i] = a * m[3] + b * m[4] + c * m[5];
        v[6 + i] = a * m[6] + b * m[7] + c * m[8];
        v[9 + i] = a * m[9] + b * m[10] + c * m[11];
    }
}

static void corner(solids *s, int part, int i, float x, float y, float z)
{
    const float *v = &s->v[12 * part];
    int32_t *e = &s->edge[4 * part];
    float k = s->focal / (v[2] + v[5] * x + v[8] * y + v[11] * z);
    /* 1000 more and less: the cast cuts toward 0 */
    int32_t sx = (int32_t)((v[0] + v[3] * x + v[6] * y + v[9] * z) * k + 1000.5f) - 1000 + s->w / 2;
    int32_t sy = s->tall / 2 + 1000 - (int32_t)((v[1] + v[4] * x + v[7] * y + v[10] * z) * k + 1000.5f);
    s->x[16 * part + i] = sx;
    s->y[16 * part + i] = sy;
    if (sx < e[0]) e[0] = sx;
    if (sy < e[1]) e[1] = sy;
    if (sx > e[2]) e[2] = sx;
    if (sy > e[3]) e[3] = sy;
}

static void corners(solids *s, int part)
{
    int32_t *e = &s->edge[4 * part];
    const float *h = &s->h[3 * part];
    e[0] = e[1] = 100000;
    e[2] = e[3] = -100000;
    if (s->kind[part] == BOX) {
        for (int i = 0; i < 8; i++)
            corner(s, part, i, i & 1 ? h[0] : -h[0], i & 2 ? h[1] : -h[1], i & 4 ? h[2] : -h[2]);
    } else if (s->kind[part] == POST) {
        for (int i = 0; i < 8; i++) {
            corner(s, part, i, RIM_X[i] * h[0], RIM_Y[i] * h[0], -h[2]);
            corner(s, part, i + 8, RIM_X[i] * h[0], RIM_Y[i] * h[0], h[2]);
        }
    } else {
        /* the middle and the radius */
        corner(s, part, 0, 0.0f, 0.0f, 0.0f);
        int32_t r = (int32_t)(h[0] * s->focal / s->v[12 * part + 2] + 0.5f);
        s->x[16 * part + 1] = r;
        e[0] -= r;
        e[1] -= r;
        e[2] += r;
        e[3] += r;
    }
}

static bool overlap(const solids *s, int part_a, int part_b)
{
    const int32_t *a = &s->edge[4 * part_a], *b = &s->edge[4 * part_b];
    return a[0] <= b[2] && b[0] <= a[2] && a[1] <= b[3] && b[1] <= a[3];
}

/* How far a part goes from its middle in a direction. */
static float reach(const solids *s, int part, float x, float y, float z)
{
    const float *v = &s->v[12 * part + 3], *h = &s->h[3 * part];
    float r = 0.0f;
    for (int j = 0; j < 3; j++, v += 3)
        r += fabsf(v[0] * x + v[1] * y + v[2] * z) * h[j];
    return r;
}

/* 1 when a is in front of b, -1 when it is behind. */
static int32_t front(const solids *s, int a, int b)
{
    float gap = -1000000.0f;
    int32_t side = 1;
    for (int i = 0; i < 6; i++) {
        int p = i < 3 ? a : b, q = i < 3 ? b : a, j = i % 3;
        const float *pv = &s->v[12 * p], *qv = &s->v[12 * q];
        float x = pv[3 + 3 * j], y = pv[4 + 3 * j], z = pv[5 + 3 * j];
        float mid = pv[0] * x + pv[1] * y + pv[2] * z;
        float d = qv[0] * x + qv[1] * y + qv[2] * z - mid;
        float sign = d < 0.0f ? -1.0f : 1.0f;
        float half = s->h[3 * p + j];
        float apart = d * sign - half - reach(s, q, x, y, z);
        if (apart > gap) {
            gap = apart;
            /* the eye is at 0: is it beyond the plane, where q is? */
            bool eye_at_q = -mid * sign - half - apart / 2.0f > 0.0f;
            side = eye_at_q == (i < 3) ? -1 : 1;
        }
    }
    return side;
}

/* order: the farthest first. wait: how many are behind a part, not drawn yet. */
static void sort_parts(solids *s)
{
    int n = s->n;
    memset(s->wait, 0, sizeof(int32_t) * n);
    for (int i = 0; i < n; i++) {
        for (int j = i + 1; j < n; j++) {
            int32_t o = overlap(s, i, j) ? front(s, i, j) : 0;
            s->over[i * n + j] = o;
            s->over[j * n + i] = -o;
            if (o > 0) s->wait[i]++;
            else if (o < 0) s->wait[j]++;
        }
    }
    for (int k = 0; k < n; k++) {
        /* Of those that nothing is behind of, the farthest; else of all. */
        int best = -1;
        bool free = false;
        for (int i = 0; i < n; i++) {
            int32_t w = s->wait[i];
            if (w < 0) continue;
            if (best < 0 || (w == 0 && !free) || ((w == 0) == free && s->v[12 * i + 2] > s->v[12 * best + 2])) {
                best = i;
                free = w == 0;
            }
        }
        s->order[k] = best;
        s->wait[best] = -1;
        for (int i = 0; i < n; i++)
            if (s->wait[i] > 0 && s->over[i * n + best] > 0) s->wait[i]--;
    }
}

/* Which of its four colors a face has that looks this way. */
static int32_t shade(const solids *s, int part, float x, float y, float z)
{
    float l = x * s->sun[0] + y * s->sun[1] + z * s->sun[2];
    return s->shades[4 * part + (l > 0.65f ? 3 : l > 0.3f ? 2 : l > -0.1f ? 1 : 0)];
}

static void three(solids *s, int a, int b, int c, int32_t color)
{
    int32_t *t = &s->tri[6 * s->k];
    t[0] = s->x[a];
    t[1] = s->y[a];
    t[2] = s->x[b];
    t[3] = s->y[b];
    t[4] = s->x[c];
    t[5] = s->y[c];
    s->tint[s->k++] = color;
}

static void four(solids *s, int a, int b, int c, int d, int32_t color)
{
    three(s, a, b, c, color);
    three(s, a, c, d, color);
}

static void face(solids *s, int q, const int32_t *f, int32_t color)
{
    four(s, q + f[0], q + f[1], q + f[2], q + f[3], color);
}

static void show_box(solids *s, int part)
{
    const float *v = &s->v[12 * part];
    int q = 16 * part;
    for (int j = 0; j < 3; j++) {
        float x = v[3 + 3 * j], y = v[4 + 3 * j], z = v[5 + 3 * j];
        float mid = v[0] * x + v[1] * y + v[2] * z;
        float half = s->h[3 * part + j];
        if (mid < -half) face(s, q, &FACES[8 * j], shade(s, part, x, y, z));
        else if (mid > half) face(s, q, &FACES[8 * j + 4], shade(s, part, -x, -y, -z));
    }
}

static void cap(solids *s, int q, int32_t color)
{
    four(s, q, q + 1, q + 2, q + 3, color);
    four(s, q, q + 3, q + 4, q + 5, color);
    four(s, q, q + 5, q + 6, q + 7, color);
}

static void show_post(solids *s, int part)
{
    const float *v = &s->v[12 * part];
    int q = 16 * part;
    /* its middle along its own axes, seen from the eye */
    float ax = v[0] * v[3] + v[1] * v[4] + v[2] * v[5];
    float ay = v[0] * v[6] + v[1] * v[7] + v[2] * v[8];
    float az = v[0] * v[9] + v[1] * v[10] + v[2] * v[11];
    float half = s->h[3 * part + 2], r = s->h[3 * part] * 0.9238795f;
    for (int i = 0; i < 8; i++) {
        /* side i is between the corners i - 1 and i */
        float sx = SIDE_X[i], sy = SIDE_Y[i];
        if (ax * sx + ay * sy < -r) {
            int l = (i + 7) & 7;
            four(s, q + l, q + i, q + i + 8, q + l + 8,
                 shade(s, part, v[3] * sx + v[6] * sy, v[4] * sx + v[7] * sy, v[5] * sx + v[8] * sy));
        }
    }
    if (az < -half) cap(s, q + 8, shade(s, part, v[9], v[10], v[11]));
    else if (az > half) cap(s, q, shade(s, part, -v[9], -v[10], -v[11]));
}

/* A ball is a circle: its middle and its radius, the color as -1 - color. */
static void show_ball(solids *s, int part)
{
    int q = 16 * part;
    three(s, q, q, q, -1 - s->shades[4 * part + 2]);
    s->tri[6 * s->k - 4] = s->x[q + 1];
}

static void paint(solids *s)
{
    for (int i = 0; i < s->n; i++) {
        see(s, i);
        corners(s, i);
    }
    sort_parts(s);
    s->k = 0;
    for (int i = 0; i < s->n; i++) {
        int p = s->order[i];
        const int32_t *e = &s->edge[4 * p];
        if (e[2] >= 0 && e[0] < s->w && e[3] >= 0 && e[1] < s->tall) {
            if (s->kind[p] == BOX) show_box(s, p);
            else if (s->kind[p] == POST) show_post(s, p);
            else show_ball(s, p);
        }
    }
}

/* ---- from and to Ruby ------------------------------------------------------ */

static const struct mrb_data_type PACKED = { "HandPacked", mrb_free };

/* The packed arrays of an object, made anew when it has another number of parts. */
static solids *packed(mrb_state *mrb, mrb_value self)
{
    mrb_sym name = mrb_intern_lit(mrb, "@packed");
    mrb_int n = mrb_as_int(mrb, mrb_iv_get(mrb, self, mrb_intern_lit(mrb, "@n")));
    mrb_value held = mrb_iv_get(mrb, self, name);
    solids *s = mrb_nil_p(held) ? NULL : mrb_data_get_ptr(mrb, held, &PACKED);
    if (s && s->n == n) return s;
    if (n < 12 || n > 1000) mrb_raise(mrb, E_RANGE_ERROR, "parts");

    size_t words = (size_t)n * (12 + 12 + 3 + 1 + 16 + 16 + 4 + 1 + n + 1 + 4 + 6 * 14 + 14);
    s = mrb_calloc(mrb, 1, sizeof(solids) + 4 * words);
    s->n = (int32_t)n;
    float *f = (float *)(s + 1);
    s->m = f; f += 12 * n;
    s->v = f; f += 12 * n;
    s->h = f; f += 3 * n;
    int32_t *i = (int32_t *)f;
    s->kind = i; i += n;
    s->x = i; i += 16 * n;
    s->y = i; i += 16 * n;
    s->edge = i; i += 4 * n;
    s->wait = i; i += n;
    s->over = i; i += n * n;
    s->order = i; i += n;
    s->shades = i; i += 4 * n;
    s->tri = i; i += 6 * 14 * n;
    s->tint = i;
    mrb_iv_set(mrb, self, name, mrb_obj_value(mrb_data_object_alloc(mrb, mrb->object_class, s, &PACKED)));
    return s;
}

static mrb_value *elements(mrb_state *mrb, mrb_value self, const char *name, int n, bool writes)
{
    mrb_value v = mrb_iv_get(mrb, self, mrb_intern_cstr(mrb, name));
    if (!mrb_array_p(v) || RARRAY_LEN(v) < n) mrb_raisef(mrb, E_TYPE_ERROR, "%s", name);
    if (writes) mrb_ary_modify(mrb, mrb_ary_ptr(v));
    return RARRAY_PTR(v);
}

static void floats_in(mrb_state *mrb, mrb_value self, const char *name, float *to, int n)
{
    const mrb_value *v = elements(mrb, self, name, n, false);
    for (int i = 0; i < n; i++) to[i] = mrb_float_p(v[i]) ? (float)mrb_float(v[i]) : (float)mrb_as_float(mrb, v[i]);
}

static void ints_in(mrb_state *mrb, mrb_value self, const char *name, int32_t *to, int n)
{
    const mrb_value *v = elements(mrb, self, name, n, false);
    for (int i = 0; i < n; i++) to[i] = (int32_t)mrb_as_int(mrb, v[i]);
}

static void floats_out(mrb_state *mrb, mrb_value self, const char *name, const float *from, int n)
{
    mrb_value *v = elements(mrb, self, name, n, true);
    for (int i = 0; i < n; i++) SET_FLOAT_VALUE(mrb, v[i], from[i]);
}

static void ints_out(mrb_state *mrb, mrb_value self, const char *name, const int32_t *from, int n)
{
    mrb_value *v = elements(mrb, self, name, n, true);
    for (int i = 0; i < n; i++) SET_INT_VALUE(mrb, v[i], from[i]);
}

static int32_t int_in(mrb_state *mrb, mrb_value self, const char *name)
{
    return (int32_t)mrb_as_int(mrb, mrb_iv_get(mrb, self, mrb_intern_cstr(mrb, name)));
}

static mrb_value rb_put_arm(mrb_state *mrb, mrb_value self)
{
    mrb_float gc, gs, lc, ls;
    mrb_get_args(mrb, "ffff", &gc, &gs, &lc, &ls);
    int64_t t0 = now_us();
    solids *s = packed(mrb, self);
    floats_in(mrb, self, "@c", s->c, 6);
    floats_in(mrb, self, "@s", s->s, 6);
    floats_in(mrb, self, "@f", s->f, 12);           /* the base; the others are made here */
    int64_t t1 = now_us();
    put_arm(s, (float)gc, (float)gs, (float)lc, (float)ls);
    int64_t t2 = now_us();
    floats_out(mrb, self, "@f", s->f, 12 * 8);
    floats_out(mrb, self, "@m", s->m, 12 * 12);
    s_times[0] = t1 - t0;
    s_times[1] = t2 - t1;
    s_times[2] = now_us() - t2;
    return mrb_nil_value();
}

static mrb_value rb_paint(mrb_state *mrb, mrb_value self)
{
    int64_t t0 = now_us();
    solids *s = packed(mrb, self);
    floats_in(mrb, self, "@m", s->m, 12 * s->n);
    floats_in(mrb, self, "@h", s->h, 3 * s->n);
    floats_in(mrb, self, "@eye", s->eye, 12);
    floats_in(mrb, self, "@sun", s->sun, 3);
    ints_in(mrb, self, "@kind", s->kind, s->n);
    ints_in(mrb, self, "@shades", s->shades, 4 * s->n);
    s->w = int_in(mrb, self, "@w");
    s->tall = int_in(mrb, self, "@tall");
    s->focal = (float)mrb_as_float(mrb, mrb_iv_get(mrb, self, mrb_intern_lit(mrb, "@focal")));
    int64_t t1 = now_us();
    paint(s);
    int64_t t2 = now_us();
    ints_out(mrb, self, "@tri", s->tri, 6 * s->k);
    ints_out(mrb, self, "@tint", s->tint, s->k);
    mrb_iv_set(mrb, self, mrb_intern_lit(mrb, "@k"), mrb_int_value(mrb, s->k));
    s_times[0] += t1 - t0;
    s_times[1] += t2 - t1;
    s_times[2] += now_us() - t2;
    return mrb_int_value(mrb, s->k);
}

/* times -> [copying in, the calculation, copying out], us, of the last put_arm
 * and the paint after it */
static mrb_value rb_times(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value r[3];
    for (int i = 0; i < 3; i++) r[i] = mrb_int_value(mrb, s_times[i]);
    return mrb_ary_new_from_values(mrb, 3, r);
}

void hand_packed_init(mrb_state *mrb)
{
    struct RClass *m = mrb_define_module(mrb, "HandPacked");
    mrb_define_method(mrb, m, "put_arm", rb_put_arm, MRB_ARGS_REQ(4));
    mrb_define_method(mrb, m, "paint", rb_paint, MRB_ARGS_NONE());
    mrb_define_method(mrb, m, "times", rb_times, MRB_ARGS_NONE());
}
