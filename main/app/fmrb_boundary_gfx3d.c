/*
 * The app boundary's 3D lines (doc/line_batch_3d L2, L3): FmrbGfx's
 * draw_mesh_raw, draw_lines3d_raw and project3d_raw, the C bodies behind
 * fmrb_gen/fmrb_boundary.h (Ruby only, %a{fmrb.ruby}).
 *
 * The calculation is components/fmrb_gfx/fmrb_gfx3d.c (integers, the same on
 * every build); what comes out are 2D lines, sent with draw_lines_raw a
 * command's worth at a time, so the drawing side and the link have nothing
 * new. A line off the drawer's area is not sent.
 *
 * The packed forms (what FmrbGfx::Mesh and FmrbGfx::Camera3D keep, little
 * endian):
 *   cam     11 int32 (fmrb_gfx3d.h FMRB_G3D_CAM_*)
 *   points  3 int32 a point
 *   edges   2 uint16 a line (point numbers)
 *   colors  1 byte (every line), or one a line
 *   pose    8 int32 (FMRB_G3D_POSE_*; the color -1 for the shape's own)
 *   coords  6 int32 a line (draw_lines3d: x0, y0, z0, x1, y1, z1)
 */
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "fmrb_gen/fmrb_boundary.h"
#include "fmrb_gfx3d.h"
#include "fmrb_gfx_msg.h"

#define ERR_FAILED FMRB_BOUNDARY_ERR_FAILED
#define ERR_ARG    FMRB_BOUNDARY_ERR_ARG

static int32_t rd32(const uint8_t *p)
{
    return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

static void rd32s(const uint8_t *p, int32_t *out, int n)
{
    for (int i = 0; i < n; i++) out[i] = rd32(p + 4 * i);
}

/* The 2D lines on their way out: a command's worth, then draw_lines_raw. */
typedef struct {
    int32_t gfx;
    bool per_line;
    uint8_t one;
    int32_t k;
    int32_t sent;
    bool failed;
    uint8_t xy[8 * FMRB_GFX_LINES_MAX];
    uint8_t cols[FMRB_GFX_LINES_MAX];
} out_t;

static void out_flush(out_t *o)
{
    if (o->k == 0) return;
    const int32_t r = fmrb_bnd_gfx_draw_lines_raw(o->gfx, o->xy, 8 * o->k,
                                                  o->per_line ? o->cols : &o->one,
                                                  o->per_line ? o->k : 1);
    if (r < 0) o->failed = true;
    o->k = 0;
}

static void out_add(out_t *o, const int16_t l[4], uint8_t color)
{
    uint8_t *p = o->xy + 8 * o->k;
    for (int j = 0; j < 4; j++) {
        const uint16_t v = (uint16_t)l[j];
        p[2 * j] = (uint8_t)(v & 0xFF);
        p[2 * j + 1] = (uint8_t)(v >> 8);
    }
    o->cols[o->k] = color;
    o->k++;
    o->sent++;
    if (o->k == (o->per_line ? FMRB_GFX_LINES_EACH_MAX : FMRB_GFX_LINES_MAX)) out_flush(o);
}

static void out_init(out_t *o, int32_t gfx, bool per_line, uint8_t one)
{
    o->gfx = gfx;
    o->per_line = per_line;
    o->one = one;
    o->k = 0;
    o->sent = 0;
    o->failed = false;
}

static int32_t out_end(out_t *o)
{
    out_flush(o);
    return o->failed ? ERR_FAILED : o->sent;
}

int32_t fmrb_bnd_gfx_draw_mesh_raw(int32_t gfx, const uint8_t *cam, int32_t cam_len,
                                   const uint8_t *points, int32_t points_len,
                                   const uint8_t *edges, int32_t edges_len,
                                   const uint8_t *colors, int32_t colors_len,
                                   const uint8_t *pose, int32_t pose_len)
{
    const int32_t max = fmrb_bnd_gfx_draw_lines_max();
    if (cam_len != 4 * FMRB_G3D_CAM_INTS || pose_len != 4 * FMRB_G3D_POSE_INTS ||
        points_len < 0 || points_len % 12 != 0 || edges_len < 0 || edges_len % 4 != 0) {
        return ERR_ARG;
    }
    const int32_t np = points_len / 12;
    const int32_t ne = edges_len / 4;
    if (np > max || ne > max || !colors || (colors_len != 1 && colors_len != ne)) {
        return ERR_ARG;
    }
    const int32_t w = fmrb_bnd_gfx_area_width(gfx);
    const int32_t h = fmrb_bnd_gfx_area_height(gfx);
    if (w < 0 || h < 0) return ERR_FAILED;
    int32_t c[FMRB_G3D_CAM_INTS], ps[FMRB_G3D_POSE_INTS];
    rd32s(cam, c, FMRB_G3D_CAM_INTS);
    rd32s(pose, ps, FMRB_G3D_POSE_INTS);
    fmrb_g3d_xf_t xf;
    fmrb_g3d_setup(&xf, c, ps);
    const int32_t over = ps[FMRB_G3D_POSE_COLOR];
    const bool per_line = over < 0 && colors_len != 1;
    out_t o;
    out_init(&o, gfx, per_line, (uint8_t)(over >= 0 ? over : colors[0]));
    for (int32_t e = 0; e < ne; e++) {
        const uint8_t *q = edges + 4 * e;
        const int32_t a = q[0] | (q[1] << 8);
        const int32_t b = q[2] | (q[3] << 8);
        if (a >= np || b >= np) continue;  // the Mesh checked them; not read past
        const uint8_t *pa = points + 12 * a;
        const uint8_t *pb = points + 12 * b;
        fmrb_g3d_vec_t va, vb;
        fmrb_g3d_point(&xf, rd32(pa), rd32(pa + 4), rd32(pa + 8), &va);
        fmrb_g3d_point(&xf, rd32(pb), rd32(pb + 4), rd32(pb + 8), &vb);
        int16_t l[4];
        if (fmrb_g3d_line(&xf, &va, &vb, w, h, l)) {
            out_add(&o, l, per_line ? colors[e] : o.one);
        }
    }
    return out_end(&o);
}

int32_t fmrb_bnd_gfx_draw_lines3d_raw(int32_t gfx, const uint8_t *cam, int32_t cam_len,
                                      const uint8_t *coords, int32_t coords_len,
                                      const uint8_t *colors, int32_t colors_len)
{
    if (cam_len != 4 * FMRB_G3D_CAM_INTS || coords_len < 0 || coords_len % 24 != 0) {
        return ERR_ARG;
    }
    const int32_t n = coords_len / 24;
    if (n > fmrb_bnd_gfx_draw_lines_max() || !colors || (colors_len != 1 && colors_len != n)) {
        return ERR_ARG;
    }
    const int32_t w = fmrb_bnd_gfx_area_width(gfx);
    const int32_t h = fmrb_bnd_gfx_area_height(gfx);
    if (w < 0 || h < 0) return ERR_FAILED;
    int32_t c[FMRB_G3D_CAM_INTS];
    rd32s(cam, c, FMRB_G3D_CAM_INTS);
    fmrb_g3d_xf_t xf;
    fmrb_g3d_setup(&xf, c, NULL);
    const bool per_line = colors_len != 1;
    out_t o;
    out_init(&o, gfx, per_line, colors[0]);
    for (int32_t i = 0; i < n; i++) {
        int32_t v[6];
        rd32s(coords + 24 * i, v, 6);
        fmrb_g3d_vec_t va, vb;
        fmrb_g3d_point(&xf, v[0], v[1], v[2], &va);
        fmrb_g3d_point(&xf, v[3], v[4], v[5], &vb);
        int16_t l[4];
        if (fmrb_g3d_line(&xf, &va, &vb, w, h, l)) {
            out_add(&o, l, per_line ? colors[i] : o.one);
        }
    }
    return out_end(&o);
}

// Where (x, y, z) is on the screen: two int32 (sx, sy) in out, or none when
// the point is before the near plane.
int32_t fmrb_bnd_gfx_project3d_raw(const uint8_t *cam, int32_t cam_len, int32_t x, int32_t y, int32_t z,
                                   uint8_t *out, int32_t out_size)
{
    if (cam_len != 4 * FMRB_G3D_CAM_INTS || out_size < 0 || (out_size > 0 && !out)) {
        return ERR_ARG;
    }
    int32_t c[FMRB_G3D_CAM_INTS];
    rd32s(cam, c, FMRB_G3D_CAM_INTS);
    int32_t s[2];
    if (!fmrb_g3d_project(c, x, y, z, &s[0], &s[1])) {
        return FMRB_BOUNDARY_NONE;
    }
    for (int i = 0; i < 8 && i < out_size; i++) {
        out[i] = (uint8_t)((uint32_t)s[i / 4] >> (8 * (i % 4)));
    }
    return 8;
}
