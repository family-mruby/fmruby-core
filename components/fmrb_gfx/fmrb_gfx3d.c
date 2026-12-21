/*
 * The integer 3D of FmrbGfx (fmrb_gfx3d.h, doc/line_batch_3d L2, L3): a
 * shape's points to camera space, lines cut at the near and far planes,
 * projected and cut to the area. Only integers, so every build draws the
 * same lines. The products are 32x32 -> 64 bits; a 64-bit division is used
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
                   int32_t w, int32_t h, int16_t out[4])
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
