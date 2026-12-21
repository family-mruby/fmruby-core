// FmrbGfx::Mesh, FmrbGfx::Camera3D and FmrbGfx#draw_mesh / #draw_lines3d for
// the mruby apps (doc/line_batch_3d L2, L3; sig/fmrb_gfx.rbs). Set up only
// when an app first names FmrbGfx::Mesh or FmrbGfx::Camera3D
// (src/lazy_mrblib.c), so an app that draws no 3D pays nothing in its VM.
//
// A Mesh keeps its points, lines and colors as Strings in the packed form of
// the app boundary (main/app/fmrb_boundary_gfx3d.c), checked once when it is
// made; a Camera3D keeps its 11 numbers as one such String. Both are plain
// objects of the VM, so a checkpoint carries them as they are. The drawing
// calls the boundary's raw functions with what is on this stack, and
// project calls the shared calculation (components/fmrb_gfx/fmrb_gfx3d.c)
// directly.
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/string.h>
#include <mruby/variable.h>

#include "fmrb_gen/fmrb_boundary.h"
#include "fmrb_gfx3d.h"
#include "../../include/picoruby_fmrb_app.h"
#include "app_local.h"

#define CAM_BYTES (4 * FMRB_G3D_CAM_INTS)
// draw_lines3d packs this many lines at a time on the stack (24 bytes each:
// 816 bytes, two commands of one color)
#define LINES3D_CHUNK 34

static void put32(uint8_t *p, int32_t v)
{
    const uint32_t u = (uint32_t)v;
    p[0] = (uint8_t)u;
    p[1] = (uint8_t)(u >> 8);
    p[2] = (uint8_t)(u >> 16);
    p[3] = (uint8_t)(u >> 24);
}

static int32_t get32(const uint8_t *p)
{
    return (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

// An Integer, or a Float rounded (half away from zero, as Float#round),
// kept inside int32.
static int32_t num(mrb_state *mrb, mrb_value v)
{
#ifndef MRB_NO_FLOAT
    if (mrb_float_p(v)) {
        mrb_float f = mrb_float(v);
        f = f >= 0 ? f + 0.5 : f - 0.5;
        if (f >= 2147483647.0) return INT32_MAX;
        if (f <= -2147483648.0) return INT32_MIN;
        return (int32_t)f;
    }
#endif
    const mrb_int i = mrb_as_int(mrb, v);
    if (i > INT32_MAX) return INT32_MAX;
    if (i < INT32_MIN) return INT32_MIN;
    return (int32_t)i;
}

// scale: 256 is 1x; a Float is a factor (1.5 is 384).
static int32_t scale_num(mrb_state *mrb, mrb_value v)
{
#ifndef MRB_NO_FLOAT
    if (mrb_float_p(v)) {
        return num(mrb, mrb_float_value(mrb, mrb_float(v) * FMRB_G3D_ONE));
    }
#endif
    return num(mrb, v);
}

static mrb_value str_of(mrb_state *mrb, mrb_value obj, const char *iv, size_t iv_len, const char *what)
{
    mrb_value s = mrb_iv_get(mrb, obj, mrb_intern(mrb, iv, iv_len));
    if (!mrb_string_p(s)) {
        mrb_raisef(mrb, E_TYPE_ERROR, "%s", what);
    }
    return s;
}

#define STR_OF(mrb, obj, iv, what) str_of((mrb), (obj), iv, sizeof(iv) - 1, (what))

static int32_t check_ret(mrb_state *mrb, int32_t r, const char *what)
{
    if (r == FMRB_BOUNDARY_ERR_ARG) {
        mrb_raisef(mrb, E_ARGUMENT_ERROR, "%s: bad argument", what);
    } else if (r < 0) {
        mrb_raisef(mrb, E_RUNTIME_ERROR, "%s failed", what);
    }
    return r;
}

/* ---- FmrbGfx::Mesh ------------------------------------------------------- */

// Mesh.new(points, edges, color = nil)
static mrb_value mesh_initialize(mrb_state *mrb, mrb_value self)
{
    mrb_value points, edges;
    mrb_value color = mrb_nil_value();
    mrb_get_args(mrb, "AA|o", &points, &edges, &color);
    const mrb_int max = fmrb_bnd_gfx_draw_lines_max();
    const mrb_int pl = RARRAY_LEN(points);
    const mrb_int el = RARRAY_LEN(edges);
    if (pl % 3 != 0) {
        mrb_raisef(mrb, E_ARGUMENT_ERROR, "Mesh: points has %d numbers, not 3 a point", (int)pl);
    }
    if (el % 2 != 0) {
        mrb_raisef(mrb, E_ARGUMENT_ERROR, "Mesh: edges has %d numbers, not 2 a line", (int)el);
    }
    const mrb_int np = pl / 3;
    const mrb_int ne = el / 2;
    if (np > max) {
        mrb_raisef(mrb, E_ARGUMENT_ERROR, "Mesh: too many points (%d, max %d)", (int)np, (int)max);
    }
    if (ne > max) {
        mrb_raisef(mrb, E_ARGUMENT_ERROR, "Mesh: too many lines (%d, max %d)", (int)ne, (int)max);
    }
    const bool per_line = mrb_array_p(color);
    if (per_line && RARRAY_LEN(color) != ne) {
        mrb_raisef(mrb, E_ARGUMENT_ERROR, "Mesh: %d colors for %d lines", (int)RARRAY_LEN(color), (int)ne);
    }
    for (mrb_int i = 0; i < el; i++) {
        const mrb_int v = mrb_as_int(mrb, mrb_ary_ref(mrb, edges, i));
        if (v < 0 || v >= np) {
            mrb_raisef(mrb, E_ARGUMENT_ERROR, "Mesh: line %d goes to point %d, not one of the %d points",
                       (int)(i / 2), (int)v, (int)np);
        }
    }
    mrb_value ps = mrb_str_new(mrb, NULL, 12 * np);
    uint8_t *p = (uint8_t *)RSTRING_PTR(ps);
    for (mrb_int i = 0; i < pl; i++) {
        put32(p + 4 * i, num(mrb, mrb_ary_ref(mrb, points, i)));
    }
    mrb_value es = mrb_str_new(mrb, NULL, 4 * ne);
    uint8_t *e = (uint8_t *)RSTRING_PTR(es);
    for (mrb_int i = 0; i < el; i++) {
        const uint16_t v = (uint16_t)mrb_as_int(mrb, mrb_ary_ref(mrb, edges, i));
        e[2 * i] = (uint8_t)v;
        e[2 * i + 1] = (uint8_t)(v >> 8);
    }
    mrb_value cs;
    if (per_line) {
        cs = mrb_str_new(mrb, NULL, ne);
        uint8_t *c = (uint8_t *)RSTRING_PTR(cs);
        for (mrb_int i = 0; i < ne; i++) {
            c[i] = (uint8_t)mrb_as_int(mrb, mrb_ary_ref(mrb, color, i));
        }
    } else {
        const uint8_t one = mrb_nil_p(color) ? 0xFF : (uint8_t)mrb_as_int(mrb, color);
        cs = mrb_str_new(mrb, (const char *)&one, 1);
    }
    mrb_iv_set(mrb, self, mrb_intern_lit(mrb, "@_p"), ps);
    mrb_iv_set(mrb, self, mrb_intern_lit(mrb, "@_e"), es);
    mrb_iv_set(mrb, self, mrb_intern_lit(mrb, "@_c"), cs);
    return self;
}

static mrb_value mesh_point_count(mrb_state *mrb, mrb_value self)
{
    return mrb_fixnum_value(RSTRING_LEN(STR_OF(mrb, self, "@_p", "not a FmrbGfx::Mesh")) / 12);
}

static mrb_value mesh_line_count(mrb_state *mrb, mrb_value self)
{
    return mrb_fixnum_value(RSTRING_LEN(STR_OF(mrb, self, "@_e", "not a FmrbGfx::Mesh")) / 4);
}

/* ---- FmrbGfx::Camera3D --------------------------------------------------- */

static uint8_t *cam_bytes(mrb_state *mrb, mrb_value cam)
{
    mrb_value s = STR_OF(mrb, cam, "@_c", "not a FmrbGfx::Camera3D");
    if (RSTRING_LEN(s) != CAM_BYTES) {
        mrb_raise(mrb, E_TYPE_ERROR, "not a FmrbGfx::Camera3D");
    }
    mrb_str_modify(mrb, mrb_str_ptr(s));
    return (uint8_t *)RSTRING_PTR(s);
}

// Camera3D.new(x: 0, y: 0, z: 0, yaw: 0, pitch: 0, roll: 0, focal: 256,
//              cx: 0, cy: 0, near: 10, far: 0)
static mrb_value cam_initialize(mrb_state *mrb, mrb_value self)
{
    static const char *const names[FMRB_G3D_CAM_INTS] = {
        "x", "y", "z", "yaw", "pitch", "roll", "focal", "cx", "cy", "near", "far",
    };
    static const int32_t defaults[FMRB_G3D_CAM_INTS] = { 0, 0, 0, 0, 0, 0, 256, 0, 0, 10, 0 };
    mrb_sym kw_names[FMRB_G3D_CAM_INTS];
    for (int i = 0; i < FMRB_G3D_CAM_INTS; i++) kw_names[i] = mrb_intern_cstr(mrb, names[i]);
    mrb_value kw_values[FMRB_G3D_CAM_INTS];
    mrb_kwargs kwargs = { FMRB_G3D_CAM_INTS, 0, kw_names, kw_values, NULL };
    mrb_get_args(mrb, ":", &kwargs);
    uint8_t c[CAM_BYTES];
    for (int i = 0; i < FMRB_G3D_CAM_INTS; i++) {
        put32(c + 4 * i, mrb_undef_p(kw_values[i]) ? defaults[i] : num(mrb, kw_values[i]));
    }
    mrb_iv_set(mrb, self, mrb_intern_lit(mrb, "@_c"), mrb_str_new(mrb, (const char *)c, CAM_BYTES));
    return self;
}

#define CAM_FIELD(name, idx)                                                   \
    static mrb_value cam_get_##name(mrb_state *mrb, mrb_value self)            \
    {                                                                          \
        return mrb_fixnum_value(get32(cam_bytes(mrb, self) + 4 * (idx)));      \
    }                                                                          \
    static mrb_value cam_set_##name(mrb_state *mrb, mrb_value self)            \
    {                                                                          \
        mrb_value v;                                                           \
        mrb_get_args(mrb, "o", &v);                                            \
        put32(cam_bytes(mrb, self) + 4 * (idx), num(mrb, v));                  \
        return v;                                                              \
    }

CAM_FIELD(x, FMRB_G3D_CAM_X)
CAM_FIELD(y, FMRB_G3D_CAM_Y)
CAM_FIELD(z, FMRB_G3D_CAM_Z)
CAM_FIELD(yaw, FMRB_G3D_CAM_YAW)
CAM_FIELD(pitch, FMRB_G3D_CAM_PITCH)
CAM_FIELD(roll, FMRB_G3D_CAM_ROLL)
CAM_FIELD(focal, FMRB_G3D_CAM_FOCAL)
CAM_FIELD(cx, FMRB_G3D_CAM_CX)
CAM_FIELD(cy, FMRB_G3D_CAM_CY)
CAM_FIELD(near, FMRB_G3D_CAM_NEAR)
CAM_FIELD(far, FMRB_G3D_CAM_FAR)

// Three numbers into the camera from index at.
static mrb_value cam_set3(mrb_state *mrb, mrb_value self, int at)
{
    mrb_value a, b, c;
    mrb_get_args(mrb, "ooo", &a, &b, &c);
    uint8_t *p = cam_bytes(mrb, self) + 4 * at;
    put32(p, num(mrb, a));
    put32(p + 4, num(mrb, b));
    put32(p + 8, num(mrb, c));
    return self;
}

static mrb_value cam_move_to(mrb_state *mrb, mrb_value self)
{
    return cam_set3(mrb, self, FMRB_G3D_CAM_X);
}

static mrb_value cam_turn_to(mrb_state *mrb, mrb_value self)
{
    return cam_set3(mrb, self, FMRB_G3D_CAM_YAW);
}

// Camera3D#project(x, y, z) -> [sx, sy] or nil
static mrb_value cam_project(mrb_state *mrb, mrb_value self)
{
    mrb_value x, y, z;
    mrb_get_args(mrb, "ooo", &x, &y, &z);
    const uint8_t *p = cam_bytes(mrb, self);
    int32_t c[FMRB_G3D_CAM_INTS];
    for (int i = 0; i < FMRB_G3D_CAM_INTS; i++) c[i] = get32(p + 4 * i);
    int32_t sx, sy;
    if (!fmrb_g3d_project(c, num(mrb, x), num(mrb, y), num(mrb, z), &sx, &sy)) {
        return mrb_nil_value();
    }
    mrb_value pair[2] = { mrb_fixnum_value(sx), mrb_fixnum_value(sy) };
    return mrb_ary_new_from_values(mrb, 2, pair);
}

/* ---- FmrbGfx#draw_mesh / #draw_lines3d ----------------------------------- */

// draw_mesh(mesh, cam, x, y, z, yaw: 0, pitch: 0, roll: 0, scale: 256, color: nil)
static mrb_value gfx_draw_mesh(mrb_state *mrb, mrb_value self)
{
    mrb_value mesh, cam, x, y, z;
    const mrb_sym kw_names[5] = {
        mrb_intern_lit(mrb, "yaw"), mrb_intern_lit(mrb, "pitch"), mrb_intern_lit(mrb, "roll"),
        mrb_intern_lit(mrb, "scale"), mrb_intern_lit(mrb, "color"),
    };
    mrb_value kw_values[5];
    mrb_kwargs kwargs = { 5, 0, kw_names, kw_values, NULL };
    mrb_get_args(mrb, "ooooo:", &mesh, &cam, &x, &y, &z, &kwargs);
    const int32_t gfx = fmrb_gfx_mrb_drawer(mrb, self);
    mrb_value ps = STR_OF(mrb, mesh, "@_p", "draw_mesh: not a FmrbGfx::Mesh");
    mrb_value es = STR_OF(mrb, mesh, "@_e", "draw_mesh: not a FmrbGfx::Mesh");
    mrb_value cs = STR_OF(mrb, mesh, "@_c", "draw_mesh: not a FmrbGfx::Mesh");
    const uint8_t *c = cam_bytes(mrb, cam);
    uint8_t pose[4 * FMRB_G3D_POSE_INTS];
    put32(pose + 4 * FMRB_G3D_POSE_X, num(mrb, x));
    put32(pose + 4 * FMRB_G3D_POSE_Y, num(mrb, y));
    put32(pose + 4 * FMRB_G3D_POSE_Z, num(mrb, z));
    put32(pose + 4 * FMRB_G3D_POSE_YAW, mrb_undef_p(kw_values[0]) ? 0 : num(mrb, kw_values[0]));
    put32(pose + 4 * FMRB_G3D_POSE_PITCH, mrb_undef_p(kw_values[1]) ? 0 : num(mrb, kw_values[1]));
    put32(pose + 4 * FMRB_G3D_POSE_ROLL, mrb_undef_p(kw_values[2]) ? 0 : num(mrb, kw_values[2]));
    put32(pose + 4 * FMRB_G3D_POSE_SCALE,
          mrb_undef_p(kw_values[3]) ? FMRB_G3D_ONE : scale_num(mrb, kw_values[3]));
    const bool over = !mrb_undef_p(kw_values[4]) && !mrb_nil_p(kw_values[4]);
    put32(pose + 4 * FMRB_G3D_POSE_COLOR, over ? (num(mrb, kw_values[4]) & 0xFF) : -1);
    const int32_t r = fmrb_bnd_gfx_draw_mesh_raw(gfx, c, CAM_BYTES,
                                                 (const uint8_t *)RSTRING_PTR(ps), (int32_t)RSTRING_LEN(ps),
                                                 (const uint8_t *)RSTRING_PTR(es), (int32_t)RSTRING_LEN(es),
                                                 (const uint8_t *)RSTRING_PTR(cs), (int32_t)RSTRING_LEN(cs),
                                                 pose, (int32_t)sizeof(pose));
    return mrb_fixnum_value(check_ret(mrb, r, "draw_mesh"));
}

// draw_lines3d(coords, cam, colors)
static mrb_value gfx_draw_lines3d(mrb_state *mrb, mrb_value self)
{
    mrb_value coords, cam, colors;
    mrb_get_args(mrb, "Aoo", &coords, &cam, &colors);
    const mrb_int len = RARRAY_LEN(coords);
    if (len % 6 != 0) {
        mrb_raisef(mrb, E_ARGUMENT_ERROR, "draw_lines3d: coords has %d numbers, not 6 a line", (int)len);
    }
    const mrb_int n = len / 6;
    const mrb_int max = fmrb_bnd_gfx_draw_lines_max();
    if (n > max) {
        mrb_raisef(mrb, E_ARGUMENT_ERROR, "draw_lines3d: too many lines (%d, max %d)", (int)n, (int)max);
    }
    const bool per_line = mrb_array_p(colors);
    if (per_line && RARRAY_LEN(colors) != n) {
        mrb_raisef(mrb, E_ARGUMENT_ERROR, "draw_lines3d: %d colors for %d lines",
                   (int)RARRAY_LEN(colors), (int)n);
    }
    const uint8_t one = per_line ? 0 : (uint8_t)mrb_as_int(mrb, colors);
    const int32_t gfx = fmrb_gfx_mrb_drawer(mrb, self);
    uint8_t c[CAM_BYTES];
    memcpy(c, cam_bytes(mrb, cam), CAM_BYTES);
    uint8_t xyz[24 * LINES3D_CHUNK];
    uint8_t cols[LINES3D_CHUNK];
    mrb_int drawn = 0;
    mrb_int i = 0;
    while (i < n) {
        mrb_int k = 0;
        for (; k < LINES3D_CHUNK && i < n; k++, i++) {
            for (int j = 0; j < 6; j++) {
                put32(xyz + 24 * k + 4 * j, num(mrb, mrb_ary_ref(mrb, coords, i * 6 + j)));
            }
            if (per_line) cols[k] = (uint8_t)mrb_as_int(mrb, mrb_ary_ref(mrb, colors, i));
        }
        const int32_t r = fmrb_bnd_gfx_draw_lines3d_raw(gfx, c, CAM_BYTES, xyz, (int32_t)(24 * k),
                                                        per_line ? cols : &one, per_line ? (int32_t)k : 1);
        drawn += check_ret(mrb, r, "draw_lines3d");
    }
    return mrb_fixnum_value(drawn);
}

void fmrb_gfx3d_mrb_define(mrb_state *mrb)
{
    struct RClass *gfx = mrb_class_get(mrb, "FmrbGfx");
    if (mrb_const_defined_at(mrb, mrb_obj_value(gfx), mrb_intern_lit(mrb, "Camera3D"))) {
        return;  // set up already
    }
    struct RClass *mesh = mrb_define_class_under(mrb, gfx, "Mesh", mrb->object_class);
    mrb_define_method(mrb, mesh, "initialize", mesh_initialize, MRB_ARGS_ARG(2, 1));
    mrb_define_method(mrb, mesh, "point_count", mesh_point_count, MRB_ARGS_NONE());
    mrb_define_method(mrb, mesh, "line_count", mesh_line_count, MRB_ARGS_NONE());

    struct RClass *cam = mrb_define_class_under(mrb, gfx, "Camera3D", mrb->object_class);
    mrb_define_method(mrb, cam, "initialize", cam_initialize, MRB_ARGS_KEY(11, 0));
    mrb_define_method(mrb, cam, "move_to", cam_move_to, MRB_ARGS_REQ(3));
    mrb_define_method(mrb, cam, "turn_to", cam_turn_to, MRB_ARGS_REQ(3));
    mrb_define_method(mrb, cam, "project", cam_project, MRB_ARGS_REQ(3));
    // the 11 numbers, each read and set (spelled out: tools/app_base reads these lines)
    mrb_define_method(mrb, cam, "x", cam_get_x, MRB_ARGS_NONE());
    mrb_define_method(mrb, cam, "x=", cam_set_x, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, cam, "y", cam_get_y, MRB_ARGS_NONE());
    mrb_define_method(mrb, cam, "y=", cam_set_y, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, cam, "z", cam_get_z, MRB_ARGS_NONE());
    mrb_define_method(mrb, cam, "z=", cam_set_z, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, cam, "yaw", cam_get_yaw, MRB_ARGS_NONE());
    mrb_define_method(mrb, cam, "yaw=", cam_set_yaw, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, cam, "pitch", cam_get_pitch, MRB_ARGS_NONE());
    mrb_define_method(mrb, cam, "pitch=", cam_set_pitch, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, cam, "roll", cam_get_roll, MRB_ARGS_NONE());
    mrb_define_method(mrb, cam, "roll=", cam_set_roll, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, cam, "focal", cam_get_focal, MRB_ARGS_NONE());
    mrb_define_method(mrb, cam, "focal=", cam_set_focal, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, cam, "cx", cam_get_cx, MRB_ARGS_NONE());
    mrb_define_method(mrb, cam, "cx=", cam_set_cx, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, cam, "cy", cam_get_cy, MRB_ARGS_NONE());
    mrb_define_method(mrb, cam, "cy=", cam_set_cy, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, cam, "near", cam_get_near, MRB_ARGS_NONE());
    mrb_define_method(mrb, cam, "near=", cam_set_near, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, cam, "far", cam_get_far, MRB_ARGS_NONE());
    mrb_define_method(mrb, cam, "far=", cam_set_far, MRB_ARGS_REQ(1));

    mrb_define_method(mrb, gfx, "draw_mesh", gfx_draw_mesh, MRB_ARGS_REQ(5) | MRB_ARGS_KEY(5, 0));
    mrb_define_method(mrb, gfx, "draw_lines3d", gfx_draw_lines3d, MRB_ARGS_REQ(3));
}
