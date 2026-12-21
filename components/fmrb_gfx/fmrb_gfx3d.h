/**
 * @file fmrb_gfx3d.h
 * @brief The integer 3D of FmrbGfx: rotate, cut at the near and far planes,
 * project to 2D lines (doc/line_batch_3d L2, L3).
 *
 * Plain C over stdint only, the same code on every build, so a call draws the
 * same lines everywhere (only the speed differs). The callers are the app
 * boundary's draw_mesh_raw / draw_lines3d_raw / project3d_raw
 * (main/app/fmrb_boundary_gfx3d.c), which send what comes out as 2D lines
 * (draw_lines), and the host test (test/gfx3d).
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
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FMRB_G3D_TURN 1024
#define FMRB_G3D_ONE 256

/** The camera as the Ruby side packs it: 11 int32, little-endian. */
enum {
    FMRB_G3D_CAM_X, FMRB_G3D_CAM_Y, FMRB_G3D_CAM_Z,
    FMRB_G3D_CAM_YAW, FMRB_G3D_CAM_PITCH, FMRB_G3D_CAM_ROLL,
    FMRB_G3D_CAM_FOCAL, FMRB_G3D_CAM_CX, FMRB_G3D_CAM_CY,
    FMRB_G3D_CAM_NEAR, FMRB_G3D_CAM_FAR,
    FMRB_G3D_CAM_INTS
};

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
} fmrb_g3d_xf_t;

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
 * @return true and out (x0, y0, x1, y1) when there is something to draw
 */
bool fmrb_g3d_line(const fmrb_g3d_xf_t *xf, const fmrb_g3d_vec_t *a, const fmrb_g3d_vec_t *b,
                   int32_t w, int32_t h, int16_t out[4]);

/**
 * @brief Where a world point is on the screen (cam.project).
 * @return false when it is before the near plane (nothing on the screen);
 *         else sx, sy (not limited to the area)
 */
bool fmrb_g3d_project(const int32_t *cam, int32_t x, int32_t y, int32_t z, int32_t *sx, int32_t *sy);

#ifdef __cplusplus
}
#endif
