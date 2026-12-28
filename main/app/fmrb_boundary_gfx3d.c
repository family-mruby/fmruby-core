/*
 * The app boundary's 3D (doc/line_batch_3d L2 to L5): FmrbGfx's draw_mesh_raw,
 * draw_lines3d_raw, fill_mesh_raw and project3d_raw, the C bodies behind
 * fmrb_gen/fmrb_boundary.h (Ruby only, %a{fmrb.ruby}).
 *
 * The calculation is components/fmrb_gfx/fmrb_gfx3d.c (integers, the same on
 * every build); what comes out are 2D lines, sent with draw_lines_raw a
 * command's worth at a time, so the drawing side and the link have nothing
 * new. A line off the drawer's area is not sent. With the camera's fog each
 * line gets its own color (a command then holds 15 lines, not 17); a shape
 * whose bounding sphere is off the view is not worked out at all, and a
 * line whose faces all turn their backs is left out. fill_mesh_raw sends
 * filled 2D triangles the same way (fill_triangles_raw), the faces that show
 * their fronts from the farthest to the nearest.
 *
 * The packed forms (what FmrbGfx::Mesh and FmrbGfx::Camera3D keep, little
 * endian):
 *   cam     15 int32 (fmrb_gfx3d.h FMRB_G3D_CAM_*)
 *   points  3 int32 a point
 *   edges   2 uint16 a line (point numbers)
 *   colors  1 byte (every line), or one a line
 *   cull    the shape's cull data (fmrb_gfx3d.h, fmrb_g3d_cull_build), or
 *           empty for none
 *   pose    8 int32 (FMRB_G3D_POSE_*; the color -1 for the shape's own)
 *   faces   each face its point count, then its point numbers (uint16)
 *   fcolors 1 byte (every face), or one a face
 *   light   5 int32 (FMRB_G3D_LIGHT_*), or empty for the default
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

// The most faces a shape has: the most lines (Modern's draw_lines_max).
#define FACES_MAX 4096

int32_t fmrb_bnd_gfx_draw_mesh_raw(int32_t gfx, const uint8_t *cam, int32_t cam_len,
                                   const uint8_t *points, int32_t points_len,
                                   const uint8_t *edges, int32_t edges_len,
                                   const uint8_t *colors, int32_t colors_len,
                                   const uint8_t *cull, int32_t cull_len,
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
    int32_t nf = 0;
    if (cull_len != 0) {
        if (!cull || cull_len < FMRB_G3D_CULL_HEAD) return ERR_ARG;
        nf = rd32(cull + 16);
        if (nf < 0 || nf > max || nf > FACES_MAX || cull_len != fmrb_g3d_cull_size(nf, ne)) return ERR_ARG;
    }
    const int32_t w = fmrb_bnd_gfx_area_width(gfx);
    const int32_t h = fmrb_bnd_gfx_area_height(gfx);
    if (w < 0 || h < 0) return ERR_FAILED;
    int32_t c[FMRB_G3D_CAM_INTS], ps[FMRB_G3D_POSE_INTS];
    rd32s(cam, c, FMRB_G3D_CAM_INTS);
    rd32s(pose, ps, FMRB_G3D_POSE_INTS);
    fmrb_g3d_xf_t xf;
    fmrb_g3d_setup(&xf, c, ps);
    if (cull_len != 0) {
        int32_t sphere[4];
        rd32s(cull, sphere, 4);
        // off the view as a whole: it would send nothing
        if (fmrb_g3d_sphere_off(&xf, sphere, ps[FMRB_G3D_POSE_SCALE], w, h)) return 0;
    }
    // the faces that show their fronts, one bit each
    uint32_t front[FACES_MAX / 32];
    const uint8_t *edge_faces = NULL;
    int64_t eye[3];
    if (nf > 0 && fmrb_g3d_eye(c, ps, eye)) {
        const uint8_t *pl = cull + FMRB_G3D_CULL_HEAD;
        for (int32_t f = 0; f < nf; f++) {
            int32_t plane[FMRB_G3D_FACE_INTS];
            rd32s(pl + 4 * FMRB_G3D_FACE_INTS * f, plane, FMRB_G3D_FACE_INTS);
            if (f % 32 == 0) front[f / 32] = 0;
            if (fmrb_g3d_face_front(plane, eye)) front[f / 32] |= 1u << (f % 32);
        }
        edge_faces = pl + 4 * FMRB_G3D_FACE_INTS * nf;
    }
    const bool fog = fmrb_g3d_fog_on(&xf);
    const int32_t over = ps[FMRB_G3D_POSE_COLOR];
    const bool per_line = fog || (over < 0 && colors_len != 1);
    const uint8_t one = (uint8_t)(over >= 0 ? over : colors[0]);
    const bool each = over < 0 && colors_len != 1;
    out_t o;
    out_init(&o, gfx, per_line, one);
    for (int32_t e = 0; e < ne; e++) {
        if (edge_faces) {
            // a line on faces is drawn when one of them shows its front
            const int32_t f0 = edge_faces[4 * e] | (edge_faces[4 * e + 1] << 8);
            const int32_t f1 = edge_faces[4 * e + 2] | (edge_faces[4 * e + 3] << 8);
            if (f0 != FMRB_G3D_NO_FACE || f1 != FMRB_G3D_NO_FACE) {
                const bool s0 = f0 < nf && (front[f0 / 32] >> (f0 % 32)) & 1u;
                const bool s1 = f1 < nf && (front[f1 / 32] >> (f1 % 32)) & 1u;
                if (!s0 && !s1) continue;
            }
        }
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
        int32_t zmid;
        if (fmrb_g3d_line(&xf, &va, &vb, w, h, l, &zmid)) {
            const uint8_t col = each ? colors[e] : one;
            out_add(&o, l, fog ? fmrb_g3d_fog(&xf, zmid, col) : col);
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
    const bool each = colors_len != 1;
    const bool fog = fmrb_g3d_fog_on(&xf);
    out_t o;
    out_init(&o, gfx, each || fog, colors[0]);
    for (int32_t i = 0; i < n; i++) {
        int32_t v[6];
        rd32s(coords + 24 * i, v, 6);
        fmrb_g3d_vec_t va, vb;
        fmrb_g3d_point(&xf, v[0], v[1], v[2], &va);
        fmrb_g3d_point(&xf, v[3], v[4], v[5], &vb);
        int16_t l[4];
        int32_t zmid;
        if (fmrb_g3d_line(&xf, &va, &vb, w, h, l, &zmid)) {
            const uint8_t col = each ? colors[i] : o.one;
            out_add(&o, l, fog ? fmrb_g3d_fog(&xf, zmid, col) : col);
        }
    }
    return out_end(&o);
}

/* The 2D triangles on their way out, as out_t. */
typedef struct {
    int32_t gfx;
    bool per_tri;
    uint8_t color;    // of the triangles being added
    int32_t k;
    int32_t sent;
    bool failed;
    uint8_t xy[12 * FMRB_GFX_TRIANGLES_MAX];
    uint8_t cols[FMRB_GFX_TRIANGLES_MAX];
} tris_t;

static void tris_flush(tris_t *o)
{
    if (o->k == 0) return;
    const int32_t r = fmrb_bnd_gfx_fill_triangles_raw(o->gfx, o->xy, 12 * o->k, o->cols, o->per_tri ? o->k : 1);
    if (r < 0) o->failed = true;
    o->k = 0;
}

static void tris_add(void *ctx, const int16_t t[6])
{
    tris_t *o = (tris_t *)ctx;
    uint8_t *p = o->xy + 12 * o->k;
    for (int j = 0; j < 6; j++) {
        const uint16_t v = (uint16_t)t[j];
        p[2 * j] = (uint8_t)(v & 0xFF);
        p[2 * j + 1] = (uint8_t)(v >> 8);
    }
    o->cols[o->k] = o->color;
    o->k++;
    o->sent++;
    if (o->k == (o->per_tri ? FMRB_GFX_TRIANGLES_EACH_MAX : FMRB_GFX_TRIANGLES_MAX)) tris_flush(o);
}

/* Shading and fog never make 0x01 of another color: the desktop's canvases
   take it for see-through. */
static uint8_t not_see_through(uint8_t c, uint8_t color, uint8_t fog_color)
{
    return c == 0x01 && color != 0x01 && fog_color != 0x01 ? 0x02 : c;
}

/* A face to be filled. The faces are put in order this many at a time: a
   shape that shows more of them is gone through again for the next ones, so
   no room is taken for all. */
#define FILL_SORT 32
typedef struct {
    int32_t z;
    int32_t at;    // where the face is in faces
    int32_t f;
} fill_face_t;

int32_t fmrb_bnd_gfx_fill_mesh_raw(int32_t gfx, const uint8_t *cam, int32_t cam_len,
                                   const uint8_t *points, int32_t points_len,
                                   const uint8_t *faces, int32_t faces_len,
                                   const uint8_t *fcolors, int32_t fcolors_len,
                                   const uint8_t *cull, int32_t cull_len,
                                   const uint8_t *pose, int32_t pose_len,
                                   const uint8_t *light, int32_t light_len)
{
    const int32_t max = fmrb_bnd_gfx_draw_lines_max();
    if (cam_len != 4 * FMRB_G3D_CAM_INTS || pose_len != 4 * FMRB_G3D_POSE_INTS ||
        points_len < 0 || points_len % 12 != 0 || faces_len < 0 || !cull || cull_len < FMRB_G3D_CULL_HEAD ||
        (light_len != 0 && light_len != 4 * FMRB_G3D_LIGHT_INTS)) {
        return ERR_ARG;
    }
    const int32_t np = points_len / 12;
    const int32_t nf = rd32(cull + 16);
    if (nf < 0 || nf > max || np > max || cull_len < fmrb_g3d_cull_size(nf, 0) ||
        !fcolors || (fcolors_len != 1 && fcolors_len != nf)) {
        return ERR_ARG;
    }
    // the Mesh checked its faces; nothing is read past them
    int32_t at = 0;
    for (int32_t f = 0; f < nf; f++) {
        if (at + 2 > faces_len) return ERR_ARG;
        const int32_t n = faces[at] | (faces[at + 1] << 8);
        if (n < 3 || at + 2 + 2 * n > faces_len) return ERR_ARG;
        for (int32_t i = 0; i < n; i++) {
            const uint8_t *q = faces + at + 2 + 2 * i;
            if ((q[0] | (q[1] << 8)) >= np) return ERR_ARG;
        }
        at += 2 + 2 * n;
    }
    const int32_t w = fmrb_bnd_gfx_area_width(gfx);
    const int32_t h = fmrb_bnd_gfx_area_height(gfx);
    if (w < 0 || h < 0) return ERR_FAILED;
    int32_t c[FMRB_G3D_CAM_INTS], ps[FMRB_G3D_POSE_INTS];
    int32_t li[FMRB_G3D_LIGHT_INTS] = FMRB_G3D_LIGHT_DEFAULT;
    rd32s(cam, c, FMRB_G3D_CAM_INTS);
    rd32s(pose, ps, FMRB_G3D_POSE_INTS);
    if (light_len != 0) rd32s(light, li, FMRB_G3D_LIGHT_INTS);
    fmrb_g3d_xf_t xf;
    fmrb_g3d_setup(&xf, c, ps);
    int32_t sphere[4];
    rd32s(cull, sphere, 4);
    if (fmrb_g3d_sphere_off(&xf, sphere, ps[FMRB_G3D_POSE_SCALE], w, h)) return 0;
    int64_t eye[3];
    if (!fmrb_g3d_eye(c, ps, eye)) return 0;  // scale 0: nothing to fill
    fmrb_g3d_light_t lt;
    fmrb_g3d_light_setup(&lt, li, ps);

    const int32_t over = ps[FMRB_G3D_POSE_COLOR];
    tris_t o = { .gfx = gfx };
    o.per_tri = lt.on || fmrb_g3d_fog_on(&xf) || (over < 0 && fcolors_len != 1);
    fill_face_t e[FILL_SORT];
    fill_face_t last = { .z = INT32_MAX, .at = -1 };
    int32_t k;
    do {
        // the farthest of the faces after last (as deep: in the Mesh's order)
        k = 0;
        at = 0;
        for (int32_t f = 0; f < nf; f++) {
            const int32_t here = at;
            const int32_t n = faces[at] | (faces[at + 1] << 8);
            at += 2 + 2 * n;
            int32_t plane[FMRB_G3D_FACE_INTS];
            rd32s(cull + FMRB_G3D_CULL_HEAD + 4 * FMRB_G3D_FACE_INTS * f, plane, FMRB_G3D_FACE_INTS);
            if (!fmrb_g3d_face_front(plane, eye)) continue;
            const int32_t z = fmrb_g3d_face_depth(&xf, points, faces + here + 2, n);
            if (z > last.z || (z == last.z && here <= last.at)) continue;
            int32_t i = k;
            while (i > 0 && e[i - 1].z < z) i--;
            if (i == FILL_SORT) continue;
            if (k < FILL_SORT) k++;
            for (int32_t j = k - 1; j > i; j--) e[j] = e[j - 1];
            e[i] = (fill_face_t){ .z = z, .at = here, .f = f };
        }
        for (int32_t i = 0; i < k; i++) {
            int32_t plane[FMRB_G3D_FACE_INTS];
            rd32s(cull + FMRB_G3D_CULL_HEAD + 4 * FMRB_G3D_FACE_INTS * e[i].f, plane, FMRB_G3D_FACE_INTS);
            const uint8_t col = over >= 0 ? (uint8_t)over : fcolors[fcolors_len == 1 ? 0 : e[i].f];
            o.color = not_see_through(fmrb_g3d_fog(&xf, e[i].z, fmrb_g3d_shade(&lt, plane, col)), col, xf.fog_color);
            const uint8_t *q = faces + e[i].at;
            fmrb_g3d_face_triangles(&xf, points, q + 2, q[0] | (q[1] << 8), w, h, tris_add, &o);
        }
        if (k > 0) last = e[k - 1];
    } while (k == FILL_SORT);
    tris_flush(&o);
    return o.failed ? ERR_FAILED : o.sent;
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
