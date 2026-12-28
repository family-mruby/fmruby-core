/*
 * The integer 3D of FmrbGfx (fmrb_gfx3d.h, doc/line_batch_3d L2, L3, L4): a
 * shape's points to camera space, lines cut at the near and far planes,
 * projected and cut to the area; the depth fog, the faces' fronts and the
 * bounding sphere; faces filled with 2D triangles, and their light (L5). Only
 * integers, so every build draws the same lines. The products are
 * 32x32 -> 64 bits; a 64-bit division is used
 * only where the numbers do not fit 32 bits (a cut line, a point very near).
 */
#include "fmrb_gfx3d.h"

#include <stddef.h>

/* sin over a quarter turn (0..256 of 1024), Q14:
   round(16384 * sin(i * 2pi / 1024)). */
static const int16_t SIN_Q[257] = {
    0, 101, 201, 302, 402, 503, 603, 704, 804, 904, 1005, 1105,
    1205, 1306, 1406, 1506, 1606, 1706, 1806, 1906, 2006, 2105, 2205, 2305,
    2404, 2503, 2603, 2702, 2801, 2900, 2999, 3098, 3196, 3295, 3393, 3492,
    3590, 3688, 3786, 3883, 3981, 4078, 4176, 4273, 4370, 4467, 4563, 4660,
    4756, 4852, 4948, 5044, 5139, 5235, 5330, 5425, 5520, 5614, 5708, 5803,
    5897, 5990, 6084, 6177, 6270, 6363, 6455, 6547, 6639, 6731, 6823, 6914,
    7005, 7096, 7186, 7276, 7366, 7456, 7545, 7635, 7723, 7812, 7900, 7988,
    8076, 8163, 8250, 8337, 8423, 8509, 8595, 8680, 8765, 8850, 8935, 9019,
    9102, 9186, 9269, 9352, 9434, 9516, 9598, 9679, 9760, 9841, 9921, 10001,
    10080, 10159, 10238, 10316, 10394, 10471, 10549, 10625, 10702, 10778, 10853, 10928,
    11003, 11077, 11151, 11224, 11297, 11370, 11442, 11514, 11585, 11656, 11727, 11797,
    11866, 11935, 12004, 12072, 12140, 12207, 12274, 12340, 12406, 12472, 12537, 12601,
    12665, 12729, 12792, 12854, 12916, 12978, 13039, 13100, 13160, 13219, 13279, 13337,
    13395, 13453, 13510, 13567, 13623, 13678, 13733, 13788, 13842, 13896, 13949, 14001,
    14053, 14104, 14155, 14206, 14256, 14305, 14354, 14402, 14449, 14497, 14543, 14589,
    14635, 14680, 14724, 14768, 14811, 14854, 14896, 14937, 14978, 15019, 15059, 15098,
    15137, 15175, 15213, 15250, 15286, 15322, 15357, 15392, 15426, 15460, 15493, 15525,
    15557, 15588, 15619, 15649, 15679, 15707, 15736, 15763, 15791, 15817, 15843, 15868,
    15893, 15917, 15941, 15964, 15986, 16008, 16029, 16049, 16069, 16088, 16107, 16125,
    16143, 16160, 16176, 16192, 16207, 16221, 16235, 16248, 16261, 16273, 16284, 16295,
    16305, 16315, 16324, 16332, 16340, 16347, 16353, 16359, 16364, 16369, 16373, 16376,
    16379, 16381, 16383, 16384, 16384,
};

int32_t fmrb_g3d_sin(int32_t a)
{
    a &= FMRB_G3D_TURN - 1;
    if (a < 256) return SIN_Q[a];
    if (a < 512) return SIN_Q[512 - a];
    if (a < 768) return -SIN_Q[a - 512];
    return -SIN_Q[1024 - a];
}

int32_t fmrb_g3d_cos(int32_t a)
{
    return fmrb_g3d_sin(a + 256);
}

/* Camera space is kept within this (Q4: +-16M world units), so the products
   below stay inside 64 bits. */
#define CS_LIMIT ((int64_t)1 << 28)
/* With no area, a 2D end is cut to +-this. */
#define BAND_FREE 8192
/* With an area, to this much around it (bounds what the drawing side steps
   through outside the canvas). */
#define BAND_MARGIN 512

static int32_t clamp_cs(int64_t v)
{
    if (v > CS_LIMIT) return (int32_t)CS_LIMIT;
    if (v < -CS_LIMIT) return (int32_t)-CS_LIMIT;
    return (int32_t)v;
}

static int32_t clamp_i32(int32_t v, int32_t lo, int32_t hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* r = Ry(yaw) * Rx(pitch) * Rz(roll), Q14, row-major. */
static void rotation(int32_t yaw, int32_t pitch, int32_t roll, int32_t r[9])
{
    const int32_t sy = fmrb_g3d_sin(yaw), cy = fmrb_g3d_cos(yaw);
    const int32_t sp = fmrb_g3d_sin(pitch), cp = fmrb_g3d_cos(pitch);
    const int32_t sr = fmrb_g3d_sin(roll), cr = fmrb_g3d_cos(roll);
    /* Rx * Rz: Rx = [1 0 0; 0 cp sp; 0 -sp cp], Rz = [cr -sr 0; sr cr 0; 0 0 1] */
    const int32_t a[9] = {
        cr, -sr, 0,
        (cp * sr) >> 14, (cp * cr) >> 14, sp,
        (-sp * sr) >> 14, (-sp * cr) >> 14, cp,
    };
    /* Ry = [cy 0 sy; 0 1 0; -sy 0 cy] times a */
    for (int j = 0; j < 3; j++) {
        r[j] = (cy * a[j] + sy * a[6 + j]) >> 14;
        r[3 + j] = a[3 + j];
        r[6 + j] = (-sy * a[j] + cy * a[6 + j]) >> 14;
    }
}

void fmrb_g3d_setup(fmrb_g3d_xf_t *xf, const int32_t *cam, const int32_t *pose)
{
    int32_t rc[9];
    rotation(cam[FMRB_G3D_CAM_YAW], cam[FMRB_G3D_CAM_PITCH], cam[FMRB_G3D_CAM_ROLL], rc);
    int32_t ro[9] = { 16384, 0, 0, 0, 16384, 0, 0, 0, 16384 };
    int32_t scale = FMRB_G3D_ONE;
    int64_t d[3] = {
        -(int64_t)cam[FMRB_G3D_CAM_X], -(int64_t)cam[FMRB_G3D_CAM_Y], -(int64_t)cam[FMRB_G3D_CAM_Z],
    };
    if (pose) {
        rotation(pose[FMRB_G3D_POSE_YAW], pose[FMRB_G3D_POSE_PITCH], pose[FMRB_G3D_POSE_ROLL], ro);
        scale = clamp_i32(pose[FMRB_G3D_POSE_SCALE], 0, 65535);
        d[0] += pose[FMRB_G3D_POSE_X];
        d[1] += pose[FMRB_G3D_POSE_Y];
        d[2] += pose[FMRB_G3D_POSE_Z];
    }
    /* m = rc^T * ro * scale; t = rc^T * d, Q4 */
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            const int32_t v = (rc[i] * ro[j] + rc[3 + i] * ro[3 + j] + rc[6 + i] * ro[6 + j]) >> 14;
            xf->m[3 * i + j] = v * scale;
        }
        xf->t[i] = (d[0] * rc[i] + d[1] * rc[3 + i] + d[2] * rc[6 + i]) >> 10;
    }
    xf->focal = clamp_i32(cam[FMRB_G3D_CAM_FOCAL], 1, 32767);
    xf->cx = clamp_i32(cam[FMRB_G3D_CAM_CX], -32768, 32767);
    xf->cy = clamp_i32(cam[FMRB_G3D_CAM_CY], -32768, 32767);
    const int32_t near = clamp_i32(cam[FMRB_G3D_CAM_NEAR], 1, 1 << 24);
    const int32_t far = cam[FMRB_G3D_CAM_FAR];
    xf->near_q = near * 16;
    xf->far_q = far > near ? clamp_i32(far, 0, 1 << 24) * 16 : 0;
    const int32_t fog_near = clamp_i32(cam[FMRB_G3D_CAM_FOG_NEAR], 0, 1 << 24);
    const int32_t fog_far = clamp_i32(cam[FMRB_G3D_CAM_FOG_FAR], 0, 1 << 24);
    xf->fog_near_q = fog_near * 16;
    xf->fog_far_q = fog_far > fog_near ? fog_far * 16 : 0;
    xf->fog_steps = clamp_i32(cam[FMRB_G3D_CAM_FOG_STEPS], 1, FMRB_G3D_FOG_STEPS_MAX);
    xf->fog_color = (uint8_t)cam[FMRB_G3D_CAM_FOG_COLOR];
}

void fmrb_g3d_point(const fmrb_g3d_xf_t *xf, int32_t x, int32_t y, int32_t z, fmrb_g3d_vec_t *out)
{
    const int32_t *m = xf->m;
    out->x = clamp_cs((((int64_t)x * m[0] + (int64_t)y * m[1] + (int64_t)z * m[2]) >> 18) + xf->t[0]);
    out->y = clamp_cs((((int64_t)x * m[3] + (int64_t)y * m[4] + (int64_t)z * m[5]) >> 18) + xf->t[1]);
    out->z = clamp_cs((((int64_t)x * m[6] + (int64_t)y * m[7] + (int64_t)z * m[8]) >> 18) + xf->t[2]);
}

/* n / d, truncated, with a 32-bit division when both fit. */
static int64_t div64(int64_t n, int64_t d)
{
    if (n >= INT32_MIN && n <= INT32_MAX && d >= INT32_MIN && d <= INT32_MAX) {
        return (int32_t)n / (int32_t)d;
    }
    return n / d;
}

/* The end a, moved along a->b to where z is zc (a and b on either side). */
static void cut_z(fmrb_g3d_vec_t *a, const fmrb_g3d_vec_t *b, int32_t zc)
{
    const int64_t num = (int64_t)zc - a->z;
    const int64_t den = (int64_t)b->z - a->z;
    a->x = (int32_t)(a->x + div64(((int64_t)b->x - a->x) * num, den));
    a->y = (int32_t)(a->y + div64(((int64_t)b->y - a->y) * num, den));
    a->z = zc;
}

/* Projected ends are kept within +-2^30 so the 2D cut's products fit 64
   bits; only a point far to the side and right at the near plane gets
   there. */
#define SCREEN_LIMIT ((int64_t)1 << 30)

static int64_t clamp_screen(int64_t v)
{
    return v > SCREEN_LIMIT ? SCREEN_LIMIT : (v < -SCREEN_LIMIT ? -SCREEN_LIMIT : v);
}

static void project(const fmrb_g3d_xf_t *xf, const fmrb_g3d_vec_t *p, int64_t *sx, int64_t *sy)
{
    *sx = clamp_screen(xf->cx + div64((int64_t)p->x * xf->focal, p->z));
    *sy = clamp_screen(xf->cy - div64((int64_t)p->y * xf->focal, p->z));
}

enum { OUT_L = 1, OUT_R = 2, OUT_T = 4, OUT_B = 8 };

static int outcode(int64_t x, int64_t y, int64_t x0, int64_t y0, int64_t x1, int64_t y1)
{
    int c = 0;
    if (x < x0) c |= OUT_L; else if (x > x1) c |= OUT_R;
    if (y < y0) c |= OUT_T; else if (y > y1) c |= OUT_B;
    return c;
}

/* Cohen-Sutherland to the rectangle; false when nothing is left. */
static bool cut_2d(int64_t p[4], int64_t x0, int64_t y0, int64_t x1, int64_t y1)
{
    int c0 = outcode(p[0], p[1], x0, y0, x1, y1);
    int c1 = outcode(p[2], p[3], x0, y0, x1, y1);
    for (int guard = 0; guard < 8; guard++) {
        if (!(c0 | c1)) return true;
        if (c0 & c1) return false;
        const int c = c0 ? c0 : c1;
        const int64_t dx = p[2] - p[0], dy = p[3] - p[1];
        int64_t x, y;
        if (c & OUT_T) {
            x = p[0] + div64(dx * (y0 - p[1]), dy); y = y0;
        } else if (c & OUT_B) {
            x = p[0] + div64(dx * (y1 - p[1]), dy); y = y1;
        } else if (c & OUT_R) {
            y = p[1] + div64(dy * (x1 - p[0]), dx); x = x1;
        } else {
            y = p[1] + div64(dy * (x0 - p[0]), dx); x = x0;
        }
        if (c == c0) {
            p[0] = x; p[1] = y; c0 = outcode(x, y, x0, y0, x1, y1);
        } else {
            p[2] = x; p[3] = y; c1 = outcode(x, y, x0, y0, x1, y1);
        }
    }
    return !(c0 | c1);
}

bool fmrb_g3d_line(const fmrb_g3d_xf_t *xf, const fmrb_g3d_vec_t *a, const fmrb_g3d_vec_t *b,
                   int32_t w, int32_t h, int16_t out[4], int32_t *zmid)
{
    fmrb_g3d_vec_t p = *a, q = *b;
    const int32_t nz = xf->near_q;
    if (p.z < nz) {
        if (q.z < nz) return false;
        cut_z(&p, &q, nz);
    } else if (q.z < nz) {
        cut_z(&q, &p, nz);
    }
    const int32_t fz = xf->far_q;
    if (fz) {
        if (p.z > fz) {
            if (q.z > fz) return false;
            cut_z(&p, &q, fz);
        } else if (q.z > fz) {
            cut_z(&q, &p, fz);
        }
    }
    int64_t s[4];
    project(xf, &p, &s[0], &s[1]);
    project(xf, &q, &s[2], &s[3]);
    int64_t bx0 = -BAND_FREE, by0 = -BAND_FREE, bx1 = BAND_FREE, by1 = BAND_FREE;
    if (w > 0 && h > 0) {
        /* off the area: both ends beyond the same edge */
        if (outcode(s[0], s[1], 0, 0, w - 1, h - 1) & outcode(s[2], s[3], 0, 0, w - 1, h - 1)) {
            return false;
        }
        bx0 = -BAND_MARGIN;
        by0 = -BAND_MARGIN;
        bx1 = (int64_t)w - 1 + BAND_MARGIN;
        by1 = (int64_t)h - 1 + BAND_MARGIN;
    }
    if (!cut_2d(s, bx0, by0, bx1, by1)) return false;
    out[0] = (int16_t)s[0];
    out[1] = (int16_t)s[1];
    out[2] = (int16_t)s[2];
    out[3] = (int16_t)s[3];
    /* the depth of the line for the fog: its middle, as cut at the planes */
    if (zmid) *zmid = (int32_t)(((int64_t)p.z + q.z) / 2);
    return true;
}

bool fmrb_g3d_project(const int32_t *cam, int32_t x, int32_t y, int32_t z, int32_t *sx, int32_t *sy)
{
    fmrb_g3d_xf_t xf;
    fmrb_g3d_setup(&xf, cam, NULL);
    fmrb_g3d_vec_t p;
    fmrb_g3d_point(&xf, x, y, z, &p);
    if (p.z < xf.near_q) return false;
    int64_t qx, qy;
    project(&xf, &p, &qx, &qy);
    *sx = (int32_t)qx;
    *sy = (int32_t)qy;
    return true;
}


/* ---- the fog (L4) ---- */

uint8_t fmrb_g3d_mix332(uint8_t c, uint8_t f, int32_t level, int32_t steps)
{
    if (steps < 1) return c;
    if (level <= 0) return c;
    if (level >= steps) return f;
    /* red 3 bits, green 3 bits, blue 2 bits */
    static const uint8_t shift[3] = { 5, 2, 0 };
    static const uint8_t mask[3] = { 7, 7, 3 };
    uint8_t out = 0;
    for (int i = 0; i < 3; i++) {
        const int32_t a = (c >> shift[i]) & mask[i];
        const int32_t b = (f >> shift[i]) & mask[i];
        const int32_t v = (a * (steps - level) + b * level + steps / 2) / steps;
        out |= (uint8_t)(v << shift[i]);
    }
    return out;
}

uint8_t fmrb_g3d_fog(const fmrb_g3d_xf_t *xf, int32_t zmid, uint8_t color)
{
    const int32_t fn = xf->fog_near_q, ff = xf->fog_far_q;
    if (ff == 0 || zmid <= fn) return color;
    const int32_t steps = xf->fog_steps;
    const int32_t level = zmid >= ff ? steps : (int32_t)(((int64_t)zmid - fn) * steps / ((int64_t)ff - fn));
    return fmrb_g3d_mix332(color, xf->fog_color, level, steps);
}

/* ---- the cull data: made once a shape (L4) ---- */

static int32_t rd32(const uint8_t *p)
{
    return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

static void wr32(uint8_t *p, int32_t v)
{
    const uint32_t u = (uint32_t)v;
    p[0] = (uint8_t)u;
    p[1] = (uint8_t)(u >> 8);
    p[2] = (uint8_t)(u >> 16);
    p[3] = (uint8_t)(u >> 24);
}

static int32_t rd16(const uint8_t *p)
{
    return p[0] | (p[1] << 8);
}

/* floor(sqrt(v)) within 32 bits */
static uint32_t isqrt32(uint32_t v)
{
    uint32_t r = 0;
    uint32_t bit = (uint32_t)1 << 30;
    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

/* floor(sqrt(v)) */
static uint64_t isqrt64(uint64_t v)
{
    if (v <= UINT32_MAX) return isqrt32((uint32_t)v);
    uint64_t r = 0;
    uint64_t bit = (uint64_t)1 << 62;
    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

/* ceil(sqrt(v)) */
static int64_t isqrt64_up(uint64_t v)
{
    const uint64_t r = isqrt64(v);
    return (int64_t)(r * r < v ? r + 1 : r);
}

static int64_t abs64(int64_t v)
{
    return v < 0 ? -v : v;
}

int32_t fmrb_g3d_cull_size(int32_t nf, int32_t ne)
{
    return FMRB_G3D_CULL_HEAD + 4 * FMRB_G3D_FACE_INTS * nf + (nf > 0 ? 4 * ne : 0);
}

int32_t fmrb_g3d_cull_faces(const uint8_t *cull, int32_t cull_len)
{
    return cull && cull_len >= FMRB_G3D_CULL_HEAD ? rd32(cull + 16) : -1;
}

void fmrb_g3d_bound(const uint8_t *points, int32_t np, int32_t out[4])
{
    out[0] = out[1] = out[2] = out[3] = 0;
    if (np <= 0) return;
    int64_t lo[3], hi[3];
    for (int k = 0; k < 3; k++) lo[k] = hi[k] = rd32(points + 4 * k);
    for (int32_t i = 1; i < np; i++) {
        for (int k = 0; k < 3; k++) {
            const int64_t v = rd32(points + 12 * i + 4 * k);
            if (v < lo[k]) lo[k] = v;
            if (v > hi[k]) hi[k] = v;
        }
    }
    int64_t c[3];
    int64_t ext = 0;
    for (int k = 0; k < 3; k++) {
        c[k] = (lo[k] + hi[k]) >> 1;  // floor: fits int32
        out[k] = (int32_t)c[k];
        if (hi[k] - c[k] > ext) ext = hi[k] - c[k];
        if (c[k] - lo[k] > ext) ext = c[k] - lo[k];
    }
    /* the squares are taken a few bits down when the shape is that large */
    int sh = 0;
    while ((ext >> sh) >= ((int64_t)1 << 30)) sh++;
    uint64_t far2 = 0;
    for (int32_t i = 0; i < np; i++) {
        uint64_t d2 = 0;
        for (int k = 0; k < 3; k++) {
            const int64_t d = abs64(rd32(points + 12 * i + 4 * k) - c[k]) >> sh;
            d2 += (uint64_t)(d * d);
        }
        if (d2 > far2) far2 = d2;
    }
    const int64_t r = (isqrt64_up(far2) + (sh ? 1 : 0)) << sh;
    out[3] = r > INT32_MAX ? INT32_MAX : (int32_t)r;
}

void fmrb_g3d_face_plane(const uint8_t *points, int32_t np, const uint8_t *idx, int32_t n,
                         int32_t out[FMRB_G3D_FACE_INTS])
{
    /* no front: always shown */
    out[0] = out[1] = out[2] = 0;
    out[3] = -1;
    out[4] = -1;
    if (n < 3) return;
    for (int32_t i = 0; i < n; i++) {
        if (rd16(idx + 2 * i) >= np) return;
    }
    const uint8_t *p0 = points + 12 * rd16(idx);
    const int64_t o[3] = { rd32(p0), rd32(p0 + 4), rd32(p0 + 8) };
    /* the points from the first, a few bits down when the face is large */
    int64_t ext = 0;
    for (int32_t i = 1; i < n; i++) {
        const uint8_t *p = points + 12 * rd16(idx + 2 * i);
        for (int k = 0; k < 3; k++) {
            const int64_t d = abs64(rd32(p + 4 * k) - o[k]);
            if (d > ext) ext = d;
        }
    }
    int sh = 0;
    while ((ext >> sh) >= ((int64_t)1 << 20)) sh++;
    /* Newell's normal (each sum's terms stay within 2^42, at most 2^16 of them) */
    int64_t nn[3] = { 0, 0, 0 };
    for (int32_t i = 0; i < n; i++) {
        const uint8_t *pa = points + 12 * rd16(idx + 2 * i);
        const uint8_t *pb = points + 12 * rd16(idx + 2 * ((i + 1) % n));
        int64_t a[3], b[3];
        for (int k = 0; k < 3; k++) {
            a[k] = (rd32(pa + 4 * k) - o[k]) >> sh;
            b[k] = (rd32(pb + 4 * k) - o[k]) >> sh;
        }
        nn[0] += (a[1] - b[1]) * (a[2] + b[2]);
        nn[1] += (a[2] - b[2]) * (a[0] + b[0]);
        nn[2] += (a[0] - b[0]) * (a[1] + b[1]);
    }
    int64_t big = 0;
    for (int k = 0; k < 3; k++) {
        if (abs64(nn[k]) > big) big = abs64(nn[k]);
    }
    if (big == 0) return;
    int sh2 = 0;
    while ((big >> sh2) >= ((int64_t)1 << 30)) sh2++;
    uint64_t len2 = 0;
    for (int k = 0; k < 3; k++) {
        nn[k] >>= sh2;  // arithmetic shift: the direction stays
        len2 += (uint64_t)(nn[k] * nn[k]);
    }
    const int64_t len = (int64_t)isqrt64(len2);
    if (len == 0) return;
    /* Newell's normal points away from where the points are seen going
       counter-clockwise on the screen (the camera space is x right, y up,
       looking down +z), so the front is the other way */
    int64_t d = 0;
    for (int k = 0; k < 3; k++) {
        out[k] = (int32_t)(-nn[k] * 16384 / len);
        d += (int64_t)out[k] * o[k];
    }
    out[3] = (int32_t)(uint32_t)((uint64_t)d & 0xFFFFFFFFu);
    out[4] = (int32_t)(d >> 32);
}

int32_t fmrb_g3d_cull_build(const uint8_t *points, int32_t np, const uint8_t *edges, int32_t ne,
                            const uint8_t *faces, int32_t faces_len, uint8_t *out, int32_t out_size)
{
    if (np < 0 || ne < 0 || faces_len < 0 || faces_len % 2 != 0) return -1;
    /* count the faces and check their lengths */
    int32_t nf = 0;
    for (int32_t at = 0; at < faces_len; nf++) {
        const int32_t n = rd16(faces + at);
        if (n < 3 || at + 2 + 2 * n > faces_len) return -1;
        at += 2 + 2 * n;
    }
    const int32_t size = fmrb_g3d_cull_size(nf, ne);
    if (out_size < size) return -1;
    int32_t sphere[4];
    fmrb_g3d_bound(points, np, sphere);
    for (int k = 0; k < 4; k++) wr32(out + 4 * k, sphere[k]);
    wr32(out + 16, nf);
    uint8_t *pl = out + FMRB_G3D_CULL_HEAD;
    uint8_t *ef = pl + 4 * FMRB_G3D_FACE_INTS * nf;
    for (int32_t e = 0; e < ne && nf > 0; e++) {
        ef[4 * e] = ef[4 * e + 1] = ef[4 * e + 2] = ef[4 * e + 3] = 0xFF;
    }
    int32_t at = 0;
    for (int32_t f = 0; f < nf; f++) {
        const int32_t n = rd16(faces + at);
        const uint8_t *idx = faces + at + 2;
        int32_t plane[FMRB_G3D_FACE_INTS];
        fmrb_g3d_face_plane(points, np, idx, n, plane);
        for (int k = 0; k < FMRB_G3D_FACE_INTS; k++) wr32(pl + 4 * (FMRB_G3D_FACE_INTS * f + k), plane[k]);
        /* the lines along the face's sides (either way round) get the face:
           the first two faces each line meets */
        for (int32_t i = 0; i < n; i++) {
            const int32_t a = rd16(idx + 2 * i);
            const int32_t b = rd16(idx + 2 * ((i + 1) % n));
            for (int32_t e = 0; e < ne; e++) {
                const int32_t ea = rd16(edges + 4 * e), eb = rd16(edges + 4 * e + 2);
                if (!((ea == a && eb == b) || (ea == b && eb == a))) continue;
                uint8_t *slot = ef + 4 * e;
                const int32_t f0 = rd16(slot), f1 = rd16(slot + 2);
                if (f0 == f || f1 == f) continue;
                if (f0 == FMRB_G3D_NO_FACE) {
                    slot[0] = (uint8_t)f;
                    slot[1] = (uint8_t)(f >> 8);
                } else if (f1 == FMRB_G3D_NO_FACE) {
                    slot[2] = (uint8_t)f;
                    slot[3] = (uint8_t)(f >> 8);
                }
            }
        }
        at += 2 + 2 * n;
    }
    return size;
}

/* ---- per draw (L4) ---- */

bool fmrb_g3d_sphere_off(const fmrb_g3d_xf_t *xf, const int32_t sphere[4], int32_t scale, int32_t w, int32_t h)
{
    if (sphere[3] < 0) return false;
    fmrb_g3d_vec_t c;
    fmrb_g3d_point(xf, sphere[0], sphere[1], sphere[2], &c);
    /* the radius in camera space (Q4), with room for the rounding of the
       turn (Q14) and of each point */
    int64_t r = (int64_t)sphere[3] * clamp_i32(scale, 0, 65535) / 16;
    r += r / 64 + 32;
    /* near the edge of camera space the points are held there: not judged */
    if (abs64(c.x) + r >= CS_LIMIT || abs64(c.y) + r >= CS_LIMIT || abs64(c.z) + r >= CS_LIMIT) return false;
    if (c.z + r < xf->near_q) return true;
    if (xf->far_q && c.z - r > xf->far_q) return true;
    if (w <= 0 || h <= 0) return false;
    /* The four sides of the view, each moved 2 dots out: a point beyond one
       of them projects beyond that edge of the area, so every line of the
       shape has both ends beyond it and none would be sent. */
    const int64_t f = xf->focal;
    const int64_t k[4] = {
        (int64_t)xf->cx + 2,          /* left:   kL z + x f >= 0 */
        (int64_t)w - 1 + 2 - xf->cx,  /* right:  kR z - x f >= 0 */
        (int64_t)xf->cy + 2,          /* top:    kT z - y f >= 0 */
        (int64_t)h - 1 + 2 - xf->cy,  /* bottom: kB z + y f >= 0 */
    };
    const int64_t side[4] = { c.x, -c.x, -c.y, c.y };
    for (int i = 0; i < 4; i++) {
        const int64_t v = k[i] * c.z + side[i] * f;
        if (v >= 0) continue;  // the center is inside this side: no root needed
        const int64_t len = (int64_t)isqrt64((uint64_t)(f * f + k[i] * k[i])) + 1;
        if (v < -r * len) return true;
    }
    return false;
}

bool fmrb_g3d_eye(const int32_t *cam, const int32_t *pose, int64_t eye[3])
{
    const int32_t scale = clamp_i32(pose[FMRB_G3D_POSE_SCALE], 0, 65535);
    if (scale == 0) return false;
    int32_t ro[9];
    rotation(pose[FMRB_G3D_POSE_YAW], pose[FMRB_G3D_POSE_PITCH], pose[FMRB_G3D_POSE_ROLL], ro);
    const int64_t v[3] = {
        (int64_t)cam[FMRB_G3D_CAM_X] - pose[FMRB_G3D_POSE_X],
        (int64_t)cam[FMRB_G3D_CAM_Y] - pose[FMRB_G3D_POSE_Y],
        (int64_t)cam[FMRB_G3D_CAM_Z] - pose[FMRB_G3D_POSE_Z],
    };
    /* ro^T v (Q14) / scale (Q8), to Q4: / (4 scale) */
    for (int i = 0; i < 3; i++) {
        const int64_t s = v[0] * ro[i] + v[1] * ro[3 + i] + v[2] * ro[6 + i];
        eye[i] = s / (4 * (int64_t)scale);
    }
    return true;
}

bool fmrb_g3d_face_front(const int32_t plane[FMRB_G3D_FACE_INTS], const int64_t eye[3])
{
    const int64_t d = (int64_t)(((uint64_t)(uint32_t)plane[4] << 32) | (uint32_t)plane[3]);
    /* Q14 x Q4 against Q14 x 16; the eye is within 2^44 of the shape */
    int64_t s = 0;
    for (int k = 0; k < 3; k++) {
        int64_t e = eye[k];
        if (e > ((int64_t)1 << 44)) e = (int64_t)1 << 44;
        if (e < -((int64_t)1 << 44)) e = -((int64_t)1 << 44);
        s += plane[k] * e;
    }
    return s - d * 16 > 0;
}

/* ---- filled faces (L5) ---- */

int32_t fmrb_g3d_depth(const int32_t *cam, int32_t x, int32_t y, int32_t z)
{
    fmrb_g3d_xf_t xf;
    fmrb_g3d_setup(&xf, cam, NULL);
    fmrb_g3d_vec_t p;
    fmrb_g3d_point(&xf, x, y, z, &p);
    return (p.z + 8) >> 4;
}

void fmrb_g3d_light_setup(fmrb_g3d_light_t *l, const int32_t light[FMRB_G3D_LIGHT_INTS], const int32_t *pose)
{
    int64_t v[3] = { light[FMRB_G3D_LIGHT_X], light[FMRB_G3D_LIGHT_Y], light[FMRB_G3D_LIGHT_Z] };
    l->on = v[0] != 0 || v[1] != 0 || v[2] != 0;
    l->dark = clamp_i32(light[FMRB_G3D_LIGHT_DARK], 0, 256);
    l->steps = clamp_i32(light[FMRB_G3D_LIGHT_STEPS], 1, FMRB_G3D_LIGHT_STEPS_MAX);
    if (!l->on) return;
    /* some bits more, so that the root of a short one is fine enough */
    uint64_t len2 = 0;
    for (int i = 0; i < 3; i++) {
        v[i] *= 1 << 8;
        len2 += (uint64_t)((v[i] / 1024) * (v[i] / 1024));
    }
    int64_t len;
    if (len2 < ((uint64_t)1 << 20)) {
        len = (int64_t)isqrt64((uint64_t)(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]));
    } else {
        len = (int64_t)isqrt64(len2) * 1024;
    }
    int32_t ro[9];
    rotation(pose[FMRB_G3D_POSE_YAW], pose[FMRB_G3D_POSE_PITCH], pose[FMRB_G3D_POSE_ROLL], ro);
    for (int i = 0; i < 3; i++) {
        l->n[i] = (int32_t)((v[0] * ro[i] + v[1] * ro[3 + i] + v[2] * ro[6 + i]) / len);
    }
}

uint8_t fmrb_g3d_shade(const fmrb_g3d_light_t *l, const int32_t plane[FMRB_G3D_FACE_INTS], uint8_t color)
{
    if (!l->on) return color;
    /* from 0 (turned to the light) to 2^29 (turned away) */
    const int64_t s = (int64_t)plane[0] * l->n[0] + (int64_t)plane[1] * l->n[1] + (int64_t)plane[2] * l->n[2];
    int64_t away = ((int64_t)1 << 28) - s;
    if (away < 0) away = 0;
    const int32_t level = (int32_t)((away * (256 - l->dark) * l->steps + ((int64_t)1 << 36)) >> 37);
    return fmrb_g3d_mix332(color, 0, level, l->steps);
}

int32_t fmrb_g3d_face_depth(const fmrb_g3d_xf_t *xf, const uint8_t *points, const uint8_t *idx, int32_t n)
{
    int64_t sum = 0;
    for (int32_t i = 0; i < n; i++) {
        const uint8_t *p = points + 12 * rd16(idx + 2 * i);
        fmrb_g3d_vec_t v;
        fmrb_g3d_point(xf, rd32(p), rd32(p + 4), rd32(p + 8), &v);
        sum += v.z;
    }
    return (int32_t)(sum / n);
}

/* A face goes POLY_IN corners at a time (a longer one in pieces that share its
   first corner); each of the six cuts adds one at most. */
#define POLY_IN 16
#define POLY_MAX (POLY_IN + 6)

/* Keeps what of the polygon in has sign * (v[axis] - limit) >= 0 (Sutherland
   and Hodgman); v[0], v[1], v[2] are x, y, z, or x and y on the screen. */
static int cut_poly(int32_t in[][3], int n, int32_t out[][3], int axis, int32_t limit, int sign)
{
    int k = 0;
    for (int i = 0; i < n; i++) {
        const int32_t *a = in[i];
        const int32_t *b = in[i + 1 < n ? i + 1 : 0];
        const int64_t da = ((int64_t)a[axis] - limit) * sign;
        const int64_t db = ((int64_t)b[axis] - limit) * sign;
        if (da >= 0 && k < POLY_MAX) {
            for (int j = 0; j < 3; j++) out[k][j] = a[j];
            k++;
        }
        if ((da >= 0) != (db >= 0) && k < POLY_MAX) {
            for (int j = 0; j < 3; j++) {
                out[k][j] = j == axis ? limit : (int32_t)(a[j] + div64(((int64_t)b[j] - a[j]) * da, da - db));
            }
            k++;
        }
    }
    return k;
}

static void send_tri(const int32_t *a, const int32_t *b, const int32_t *c, fmrb_g3d_tri_fn fn, void *ctx)
{
    const int16_t t[6] = {
        (int16_t)a[0], (int16_t)a[1], (int16_t)b[0], (int16_t)b[1], (int16_t)c[0], (int16_t)c[1],
    };
    fn(ctx, t);
}

/* The convex polygon p on the screen as triangles: from its topmost corner
   down its two sides, always on to the higher of the two next corners. */
static void send_poly(int32_t p[][3], int n, fmrb_g3d_tri_fn fn, void *ctx)
{
    int top = 0;
    for (int i = 1; i < n; i++) {
        if (p[i][1] < p[top][1]) top = i;
    }
    int l = top, r = top;
    int sent = 0;
    for (int k = 0; k < n - 1; k++) {
        const int l2 = l + 1 < n ? l + 1 : 0;
        const int r2 = r > 0 ? r - 1 : n - 1;
        const bool left = p[l2][1] <= p[r2][1];
        const int next = left ? l2 : r2;
        if (l != r && next != l && next != r) {
            /* one without any width shows nothing its neighbors do not */
            const int64_t area = ((int64_t)p[r][0] - p[l][0]) * (p[next][1] - p[l][1]) -
                                 ((int64_t)p[next][0] - p[l][0]) * (p[r][1] - p[l][1]);
            if (area != 0) {
                send_tri(p[l], p[r], p[next], fn, ctx);
                sent++;
            }
        }
        if (left) l = l2; else r = r2;
    }
    /* seen from its edge, or too small to have a width: the line it is */
    if (sent == 0) send_tri(p[top], p[(top + n / 3) % n], p[(top + 2 * n / 3) % n], fn, ctx);
}

static void face_piece(const fmrb_g3d_xf_t *xf, int32_t a[][3], int n, int32_t w, int32_t h,
                       fmrb_g3d_tri_fn fn, void *ctx)
{
    int32_t b[POLY_MAX][3];
    int32_t (*p)[3] = a;
    int32_t (*q)[3] = b;
#define CUT(axis, limit, sign)                               \
    do {                                                     \
        n = cut_poly(p, n, q, (axis), (limit), (sign));      \
        int32_t (*swap)[3] = p;                              \
        p = q;                                               \
        q = swap;                                            \
        if (n < 3) return;                                   \
    } while (0)
    int32_t lo = p[0][2], hi = p[0][2];
    for (int i = 1; i < n; i++) {
        if (p[i][2] < lo) lo = p[i][2];
        if (p[i][2] > hi) hi = p[i][2];
    }
    if (hi < xf->near_q || (xf->far_q && lo > xf->far_q)) return;
    if (lo < xf->near_q) CUT(2, xf->near_q, 1);
    if (xf->far_q && hi > xf->far_q) CUT(2, xf->far_q, -1);
    const bool area = w > 0 && h > 0;
    const int32_t bx0 = area ? -BAND_MARGIN : -BAND_FREE, by0 = bx0;
    const int32_t bx1 = area ? w - 1 + BAND_MARGIN : BAND_FREE;
    const int32_t by1 = area ? h - 1 + BAND_MARGIN : BAND_FREE;
    int off = OUT_L | OUT_R | OUT_T | OUT_B, far_out = 0;
    for (int i = 0; i < n; i++) {
        const fmrb_g3d_vec_t v = { p[i][0], p[i][1], p[i][2] };
        int64_t x, y;
        project(xf, &v, &x, &y);
        p[i][0] = (int32_t)x;
        p[i][1] = (int32_t)y;
        if (area) off &= outcode(x, y, 0, 0, w - 1, h - 1);
        far_out |= outcode(x, y, bx0, by0, bx1, by1);
    }
    if (area && off) return;
    if (far_out & OUT_L) CUT(0, bx0, 1);
    if (far_out & OUT_R) CUT(0, bx1, -1);
    if (far_out & OUT_T) CUT(1, by0, 1);
    if (far_out & OUT_B) CUT(1, by1, -1);
#undef CUT
    send_poly(p, n, fn, ctx);
}

void fmrb_g3d_face_triangles(const fmrb_g3d_xf_t *xf, const uint8_t *points, const uint8_t *idx, int32_t n,
                             int32_t w, int32_t h, fmrb_g3d_tri_fn fn, void *ctx)
{
    /* corner 0 and corners from to from + k - 2, then on from the last one */
    for (int32_t from = 1; from + 1 < n; from += POLY_IN - 2) {
        int32_t a[POLY_MAX][3];
        int k = 0;
        for (int32_t i = 0; k < POLY_IN && i < n; i = i == 0 ? from : i + 1) {
            const uint8_t *p = points + 12 * rd16(idx + 2 * i);
            fmrb_g3d_vec_t v;
            fmrb_g3d_point(xf, rd32(p), rd32(p + 4), rd32(p + 8), &v);
            a[k][0] = v.x;
            a[k][1] = v.y;
            a[k][2] = v.z;
            k++;
        }
        face_piece(xf, a, k, w, h, fn, ctx);
    }
}
