/**
 * @file fmrb_gfx3d.h
 * @brief The integer 3D of FmrbGfx: rotate, cut at the near and far planes,
 * project to 2D lines (doc/line_batch_3d L2, L3, L4) and filled triangles (L5).
 *
 * Plain C over stdint only, the same code on every build, so a call draws the
 * same lines everywhere (only the speed differs). The callers are the app
 * boundary's draw_mesh_raw / draw_lines3d_raw / fill_mesh_raw / project3d_raw
 * (main/app/fmrb_boundary_gfx3d.c), which send what comes out as 2D lines
 * (draw_lines), the engines' FmrbGfx::Mesh (the cull data, made once) and
 * the host test (test/gfx3d). L4 added the depth fog, the faces turned away
 * and the whole shape off the view, L5 the filled faces and their light.
 *
 * Units (the same as the Ruby API, sig/fmrb_gfx.rbs FmrbGfx::Camera3D):
 * - coordinates are integers in world units; the camera looks down +z with
 *   x to the right and y up, and a point projects to
 *   (cx + x * focal / z, cy - y * focal / z)
 * - an angle is 1024 a turn (FMRB_G3D_TURN). yaw turns about y (+ looks to
 *   the right), pitch about x (+ looks up), roll about z (+ turns a shape
 *   counter-clockwise as the camera sees it, and tilts the camera to the
 *   left); a rotation is roll, then pitch, then yaw
 * - a scale is 256 for 1x (FMRB_G3D_ONE)
 * - inside, camera space keeps 4 bits under the unit (Q4) and the rotations
 *   are Q14
 * - a color is one RGB332 byte, as draw_lines sends it on every board (an
 *   RGB565 drawing side widens it the same way), so the fog's steps are
 *   RGB332 steps and every board draws the same pixels
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FMRB_G3D_TURN 1024
#define FMRB_G3D_ONE 256

/**
 * The camera as the Ruby side packs it: 15 int32, little-endian. The fog
 * (FOG_*) is on when fog_far > fog_near: a line's color goes toward
 * fog_color in fog_steps steps from fog_near to fog_far (camera depth).
 */
enum {
    FMRB_G3D_CAM_X, FMRB_G3D_CAM_Y, FMRB_G3D_CAM_Z,
    FMRB_G3D_CAM_YAW, FMRB_G3D_CAM_PITCH, FMRB_G3D_CAM_ROLL,
    FMRB_G3D_CAM_FOCAL, FMRB_G3D_CAM_CX, FMRB_G3D_CAM_CY,
    FMRB_G3D_CAM_NEAR, FMRB_G3D_CAM_FAR,
    FMRB_G3D_CAM_FOG_NEAR, FMRB_G3D_CAM_FOG_FAR, FMRB_G3D_CAM_FOG_COLOR, FMRB_G3D_CAM_FOG_STEPS,
    FMRB_G3D_CAM_INTS
};

/** fog_steps when left out, and the most. */
#define FMRB_G3D_FOG_STEPS 8
#define FMRB_G3D_FOG_STEPS_MAX 64

/** Where a shape is put: 8 int32 (the last is a color for every line, or -1). */
enum {
    FMRB_G3D_POSE_X, FMRB_G3D_POSE_Y, FMRB_G3D_POSE_Z,
    FMRB_G3D_POSE_YAW, FMRB_G3D_POSE_PITCH, FMRB_G3D_POSE_ROLL,
    FMRB_G3D_POSE_SCALE, FMRB_G3D_POSE_COLOR,
    FMRB_G3D_POSE_INTS
};

/** A point's place before the camera (Q4). */
typedef struct {
    int32_t x, y, z;
} fmrb_g3d_vec_t;

/** A shape's (or the world's) points to the camera, and the projection. */
typedef struct {
    int32_t m[9];      /**< point -> camera, Q14 times the scale (Q8): >> 18 to Q4 */
    int64_t t[3];      /**< the shape's place in camera space, Q4 */
    int32_t focal, cx, cy;
    int32_t near_q, far_q;  /**< Q4; far_q 0 for none */
    int32_t fog_near_q, fog_far_q;  /**< Q4; fog_far_q 0 for no fog */
    int32_t fog_steps;
    uint8_t fog_color;
} fmrb_g3d_xf_t;

/*
 * A shape's cull data (FmrbGfx::Mesh keeps it, made once by
 * fmrb_g3d_cull_build), little-endian:
 *   4 int32   the bounding sphere: center x, y, z and radius (shape units)
 *   int32     nf, the number of faces (0 for a shape without faces)
 *   nf x 5 int32  each face's plane: its front normal (Q14) and the normal
 *             times a point of it as an int64 (low, high)
 *   ne x 2 uint16 (only when nf > 0) the faces each line is a side of
 *             (FMRB_G3D_NO_FACE for none)
 */
#define FMRB_G3D_CULL_HEAD 20
#define FMRB_G3D_FACE_INTS 5
#define FMRB_G3D_NO_FACE 0xFFFF

/** sin of an angle (1024 a turn), Q14 (16384 = 1). */
int32_t fmrb_g3d_sin(int32_t a);
/** cos of an angle (1024 a turn), Q14. */
int32_t fmrb_g3d_cos(int32_t a);

/**
 * @brief Set up the transform of a shape put at pose before the camera cam.
 * @param cam  FMRB_G3D_CAM_INTS values
 * @param pose FMRB_G3D_POSE_INTS values, or NULL for the world itself
 *             (no move, no turn, 1x)
 */
void fmrb_g3d_setup(fmrb_g3d_xf_t *xf, const int32_t *cam, const int32_t *pose);

/** A point of the shape in camera space (Q4, kept within +-2^28). */
void fmrb_g3d_point(const fmrb_g3d_xf_t *xf, int32_t x, int32_t y, int32_t z, fmrb_g3d_vec_t *out);

/**
 * @brief The 2D line of a line between two camera-space points.
 *
 * Cut where it crosses the near plane (and the far plane); none when it is
 * all before the near plane, past the far plane, or off the area (both ends
 * beyond the same edge of 0..w-1, 0..h-1). An end far outside is cut to a
 * band around the area so the numbers fit int16. w or h 0: no area (the band
 * is +-8192).
 * @param zmid NULL, or where the depth of the line's middle (Q4, as cut) goes
 * @return true and out (x0, y0, x1, y1) when there is something to draw
 */
bool fmrb_g3d_line(const fmrb_g3d_xf_t *xf, const fmrb_g3d_vec_t *a, const fmrb_g3d_vec_t *b,
                   int32_t w, int32_t h, int16_t out[4], int32_t *zmid);

/**
 * @brief The color of a line zmid deep (fmrb_g3d_line's) in the camera's
 * fog: color itself without fog or before fog_near, fog_color from fog_far.
 */
uint8_t fmrb_g3d_fog(const fmrb_g3d_xf_t *xf, int32_t zmid, uint8_t color);

/** true when the camera has fog (every line then gets a color of its own). */
static inline bool fmrb_g3d_fog_on(const fmrb_g3d_xf_t *xf)
{
    return xf->fog_far_q != 0;
}

/**
 * @brief RGB332 color c moved level / steps of the way to f, each of red,
 * green and blue on its own (rounded).
 */
uint8_t fmrb_g3d_mix332(uint8_t c, uint8_t f, int32_t level, int32_t steps);

/** Bytes of the cull data of a shape with nf faces and ne lines. */
int32_t fmrb_g3d_cull_size(int32_t nf, int32_t ne);

/**
 * @brief The bounding sphere of np packed points (3 int32 each): the middle
 * of their box and a radius that holds them all.
 * @param out center x, y, z and the radius
 */
void fmrb_g3d_bound(const uint8_t *points, int32_t np, int32_t out[4]);

/**
 * @brief A face's plane (FMRB_G3D_FACE_INTS int32).
 *
 * The face is n packed point numbers (uint16), going counter-clockwise as
 * its front is seen on the screen. A face whose points are all on one line
 * has no front (normal 0), and counts as always facing the camera.
 */
void fmrb_g3d_face_plane(const uint8_t *points, int32_t np, const uint8_t *idx, int32_t n,
                         int32_t out[FMRB_G3D_FACE_INTS]);

/**
 * @brief The whole cull data of a shape.
 * @param faces each face as its point count, then its point numbers (all
 *              uint16); the engines check the numbers before
 * @return the bytes written (fmrb_g3d_cull_size), or -1 when out is short or
 *         a face is bad
 */
int32_t fmrb_g3d_cull_build(const uint8_t *points, int32_t np, const uint8_t *edges, int32_t ne,
                            const uint8_t *faces, int32_t faces_len, uint8_t *out, int32_t out_size);

/**
 * @brief Whether a shape's bounding sphere (center and radius in shape
 * units, put by the transform with scale) is all off the view: before the
 * near plane, past the far plane or beyond one edge of the area (w, h; no
 * side test when 0). Such a shape would send no line at all.
 */
bool fmrb_g3d_sphere_off(const fmrb_g3d_xf_t *xf, const int32_t sphere[4], int32_t scale, int32_t w, int32_t h);

/**
 * @brief The camera's place in the shape's own units (Q4), to tell its
 * faces' fronts from their backs.
 * @return false when there is no such place (scale 0)
 */
bool fmrb_g3d_eye(const int32_t *cam, const int32_t *pose, int64_t eye[3]);

/** Whether a face (its plane) shows its front to the eye (fmrb_g3d_eye's). */
bool fmrb_g3d_face_front(const int32_t plane[FMRB_G3D_FACE_INTS], const int64_t eye[3]);

/**
 * @brief Where a world point is on the screen (cam.project).
 * @return false when it is before the near plane (nothing on the screen);
 *         else sx, sy (not limited to the area)
 */
bool fmrb_g3d_project(const int32_t *cam, int32_t x, int32_t y, int32_t z, int32_t *sx, int32_t *sy);

/* ---- filled faces (L5) ---- */

/** How deep a world point is before the camera (world units, rounded;
 *  negative behind it): cam.depth. */
int32_t fmrb_g3d_depth(const int32_t *cam, int32_t x, int32_t y, int32_t z);

/**
 * The light of fill_mesh as it is packed: 5 int32. X, Y, Z is the direction
 * the light comes from, in the world (any length; 0, 0, 0 for no light: the
 * colors as they are), DARK how much of its color a face turned straight away
 * from it keeps (0 to 256), STEPS how many steps there are between.
 */
enum {
    FMRB_G3D_LIGHT_X, FMRB_G3D_LIGHT_Y, FMRB_G3D_LIGHT_Z,
    FMRB_G3D_LIGHT_DARK, FMRB_G3D_LIGHT_STEPS,
    FMRB_G3D_LIGHT_INTS
};

/** The light when none is given: from above, a little left, on the viewer's
 *  side of a camera that is not turned. */
#define FMRB_G3D_LIGHT_DEFAULT { -1, 3, -2, 32, 16 }
#define FMRB_G3D_LIGHT_STEPS_MAX 64

/** The light turned into a shape's own directions. */
typedef struct {
    int32_t n[3];      /**< one long, Q14 */
    int32_t dark, steps;
    bool on;
} fmrb_g3d_light_t;

/** Turn the light into the directions of a shape put at pose. */
void fmrb_g3d_light_setup(fmrb_g3d_light_t *l, const int32_t light[FMRB_G3D_LIGHT_INTS], const int32_t *pose);

/** The color of a face (its plane) in the light. */
uint8_t fmrb_g3d_shade(const fmrb_g3d_light_t *l, const int32_t plane[FMRB_G3D_FACE_INTS], uint8_t color);

/** How deep a face is: the middle of its points' depths (Q4). The face is n
 *  packed point numbers, all of them points of the shape. */
int32_t fmrb_g3d_face_depth(const fmrb_g3d_xf_t *xf, const uint8_t *points, const uint8_t *idx, int32_t n);

/** Takes one 2D triangle (x0, y0, x1, y1, x2, y2). */
typedef void (*fmrb_g3d_tri_fn)(void *ctx, const int16_t t[6]);

/**
 * @brief The 2D triangles that fill a flat convex face.
 *
 * Cut at the near plane (and the far plane), so a corner may become two; none
 * when it is all off the area. Far outside it is cut to the band round the
 * area, as fmrb_g3d_line does. The triangles lie across the picture from its
 * top down, so together they have few rows to fill.
 */
void fmrb_g3d_face_triangles(const fmrb_g3d_xf_t *xf, const uint8_t *points, const uint8_t *idx, int32_t n,
                             int32_t w, int32_t h, fmrb_g3d_tri_fn fn, void *ctx);

/* ---- many shapes filled together (fill_meshes) ---- */

/** One shape to fill: what fill_mesh_raw takes of it. xf is worked out in
 *  the call. */
typedef struct {
    const uint8_t *points, *faces, *fcolors, *cull;
    int32_t points_len, faces_len, fcolors_len, cull_len;
    int32_t pose[FMRB_G3D_POSE_INTS];
    fmrb_g3d_xf_t xf;
} fmrb_g3d_shape_t;

/** A face waiting for its turn. */
typedef struct {
    int32_t z;       /**< its depth (Q4) */
    int32_t at;      /**< where it is in its shape's faces */
    uint16_t shape;
    uint8_t color;
} fmrb_g3d_face_ref_t;

/** The most shapes one call takes. */
#define FMRB_G3D_SHAPES_MAX 1024

/** The faces a shape has, as its cull data tells (-1: no cull data). */
int32_t fmrb_g3d_cull_faces(const uint8_t *cull, int32_t cull_len);

/**
 * @brief Fill the faces of n shapes, the farthest face of all first
 * (main/app/fmrb_boundary_gfx3d.c, which sends the triangles).
 *
 * As fill_mesh_raw for each shape, but the faces of all are put in one order
 * by their depths, so shapes that go into each other or lie round each other
 * come out right as far as single faces can. As deep: in the order given.
 * The engines call it with memory of the app's own (nothing is allocated).
 * @param refs     room for the faces to be put in order
 * @param refs_max at least the faces of all shapes (fmrb_g3d_cull_faces)
 * @return the triangles sent, or FMRB_BOUNDARY_ERR_ARG / _FAILED
 */
int32_t fmrb_gfx3d_fill_shapes(int32_t gfx, const uint8_t *cam, int32_t cam_len, fmrb_g3d_shape_t *shapes, int32_t n,
                               const uint8_t *light, int32_t light_len, fmrb_g3d_face_ref_t *refs, int32_t refs_max);

#ifdef __cplusplus
}
#endif
