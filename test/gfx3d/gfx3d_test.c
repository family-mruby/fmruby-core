/*
 * Host test of the integer 3D (components/fmrb_gfx/fmrb_gfx3d.c) and the
 * boundary's draw_mesh_raw / draw_lines3d_raw / project3d_raw
 * (main/app/fmrb_boundary_gfx3d.c), with draw_lines_raw and the drawer's
 * area stood in here: the projection, the cuts at the near and far planes
 * and at the area, the counts and the commands the lines go out in.
 * Built with -fsanitize=undefined, which also catches an overflow.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fmrb_gen/fmrb_boundary.h"
#include "fmrb_gfx3d.h"

static int fails;
#define CHECK(cond, ...)                                    \
    do {                                                    \
        if (!(cond)) {                                      \
            printf("FAIL %s:%d: ", __FILE__, __LINE__);     \
            printf(__VA_ARGS__);                            \
            printf("\n");                                   \
            fails++;                                        \
        }                                                   \
    } while (0)

/* ---- stand-ins of the boundary ------------------------------------------ */

static int32_t area_w = 426, area_h = 240;
static int calls, lines_out, last_colors_len;
static int16_t got[4096][4];
static uint8_t got_col[4096];

int32_t fmrb_bnd_gfx_draw_lines_max(void) { return 4096; }
int32_t fmrb_bnd_gfx_area_width(int32_t gfx) { (void)gfx; return area_w; }
int32_t fmrb_bnd_gfx_area_height(int32_t gfx) { (void)gfx; return area_h; }

int32_t fmrb_bnd_gfx_draw_lines_raw(int32_t gfx, const uint8_t *coords, int32_t coords_len,
                                    const uint8_t *colors, int32_t colors_len)
{
    (void)gfx;
    const int n = coords_len / 8;
    calls++;
    last_colors_len = colors_len;
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < 4; j++) {
            got[lines_out][j] = (int16_t)(coords[8 * i + 2 * j] | (coords[8 * i + 2 * j + 1] << 8));
        }
        got_col[lines_out] = colors_len == 1 ? colors[0] : colors[i];
        lines_out++;
    }
    return n;
}

static void reset(void) { calls = 0; lines_out = 0; }

static void put32(uint8_t *p, int32_t v)
{
    for (int i = 0; i < 4; i++) p[i] = (uint8_t)((uint32_t)v >> (8 * i));
}

static void pack_cam(uint8_t *c, const int32_t *v)
{
    for (int i = 0; i < FMRB_G3D_CAM_INTS; i++) put32(c + 4 * i, v[i]);
}

/* x y z yaw pitch roll focal cx cy near far */
static const int32_t CAM0[FMRB_G3D_CAM_INTS] = { 0, 0, 0, 0, 0, 0, 220, 213, 96, 12, 2000 };

/* ---- the calculation ----------------------------------------------------- */

static void test_sin(void)
{
    CHECK(fmrb_g3d_sin(0) == 0, "sin 0");
    CHECK(fmrb_g3d_sin(256) == 16384, "sin 90");
    CHECK(fmrb_g3d_sin(512) == 0, "sin 180");
    CHECK(fmrb_g3d_sin(768) == -16384, "sin 270");
    CHECK(fmrb_g3d_cos(0) == 16384, "cos 0");
    CHECK(fmrb_g3d_sin(-256) == -16384, "sin -90");
    CHECK(fmrb_g3d_sin(1024 + 128) == fmrb_g3d_sin(128), "a turn more");
    CHECK(fmrb_g3d_sin(128) == 11585, "sin 45 is %d", fmrb_g3d_sin(128));
    for (int a = 0; a < 1024; a++) {
        CHECK(fmrb_g3d_sin(a) == -fmrb_g3d_sin(-a), "odd at %d", a);
    }
}

static void test_project(void)
{
    int32_t sx, sy;
    CHECK(fmrb_g3d_project(CAM0, 100, 50, 200, &sx, &sy) && sx == 323 && sy == 41,
          "straight ahead: %d %d", sx, sy);
    CHECK(fmrb_g3d_project(CAM0, 0, 0, 12, &sx, &sy) && sx == 213 && sy == 96, "on the near plane");
    CHECK(!fmrb_g3d_project(CAM0, 0, 0, 11, &sx, &sy), "before the near plane");
    CHECK(!fmrb_g3d_project(CAM0, 0, 0, -300, &sx, &sy), "behind");
    CHECK(fmrb_g3d_project(CAM0, 0, 0, 5000, &sx, &sy), "past the far plane is still projected");

    int32_t cam[FMRB_G3D_CAM_INTS];
    memcpy(cam, CAM0, sizeof(cam));
    cam[FMRB_G3D_CAM_YAW] = 256;  /* looks down +x */
    CHECK(fmrb_g3d_project(cam, 200, 0, 0, &sx, &sy) && sx == 213 && sy == 96, "yaw right: %d %d", sx, sy);
    CHECK(fmrb_g3d_project(cam, 200, 0, 100, &sx, &sy) && sx == 103 && sy == 96, "+z is on the left: %d", sx);
    memcpy(cam, CAM0, sizeof(cam));
    cam[FMRB_G3D_CAM_PITCH] = 256;  /* looks up */
    CHECK(fmrb_g3d_project(cam, 0, 200, 0, &sx, &sy) && sx == 213 && sy == 96, "pitch up: %d %d", sx, sy);
    memcpy(cam, CAM0, sizeof(cam));
    cam[FMRB_G3D_CAM_X] = 100;
    cam[FMRB_G3D_CAM_Z] = -200;
    CHECK(fmrb_g3d_project(cam, 200, 50, 0, &sx, &sy) && sx == 323 && sy == 41, "moved camera: %d %d", sx, sy);
    memcpy(cam, CAM0, sizeof(cam));
    cam[FMRB_G3D_CAM_ROLL] = 256;  /* the camera tilted a quarter to the left: the world's up is to the right */
    CHECK(fmrb_g3d_project(cam, 0, 100, 200, &sx, &sy) && sx == 213 + 110 && sy == 96, "roll: %d %d", sx, sy);
}

static void test_lines(void)
{
    fmrb_g3d_xf_t xf;
    fmrb_g3d_setup(&xf, CAM0, NULL);
    fmrb_g3d_vec_t a, b;
    int16_t l[4];

    fmrb_g3d_point(&xf, -100, 0, 200, &a);
    fmrb_g3d_point(&xf, 100, 0, 200, &b);
    CHECK(fmrb_g3d_line(&xf, &a, &b, 426, 240, l) && l[0] == 103 && l[1] == 96 && l[2] == 323 && l[3] == 96,
          "plain line %d %d %d %d", l[0], l[1], l[2], l[3]);

    /* across the near plane: cut at z = 12 */
    fmrb_g3d_point(&xf, 6, 0, -100, &a);
    fmrb_g3d_point(&xf, 6, 0, 100, &b);
    CHECK(fmrb_g3d_line(&xf, &a, &b, 426, 240, l) && l[0] == 213 + 6 * 220 / 12 && l[2] == 213 + 6 * 220 / 100,
          "cut at near: %d %d", l[0], l[2]);
    CHECK(fmrb_g3d_line(&xf, &b, &a, 426, 240, l) && l[2] == 213 + 6 * 220 / 12, "cut at near, reversed");
    /* all before it */
    fmrb_g3d_point(&xf, 6, 0, -100, &a);
    fmrb_g3d_point(&xf, 6, 0, 11, &b);
    CHECK(!fmrb_g3d_line(&xf, &a, &b, 426, 240, l), "all before near");
    /* past the far plane, and across it */
    fmrb_g3d_point(&xf, 0, 0, 2100, &a);
    fmrb_g3d_point(&xf, 10, 0, 3000, &b);
    CHECK(!fmrb_g3d_line(&xf, &a, &b, 426, 240, l), "all past far");
    fmrb_g3d_point(&xf, 1000, 0, 1000, &a);
    fmrb_g3d_point(&xf, 1000, 0, 3000, &b);
    CHECK(fmrb_g3d_line(&xf, &a, &b, 426, 240, l) && l[2] == 213 + 1000 * 220 / 2000, "cut at far: %d", l[2]);
    /* off the area: all to the right, all above */
    fmrb_g3d_point(&xf, 2000, 0, 200, &a);
    fmrb_g3d_point(&xf, 3000, 50, 300, &b);
    CHECK(!fmrb_g3d_line(&xf, &a, &b, 426, 240, l), "off to the right");
    fmrb_g3d_point(&xf, -10, 500, 200, &a);
    fmrb_g3d_point(&xf, 10, 600, 200, &b);
    CHECK(!fmrb_g3d_line(&xf, &a, &b, 426, 240, l), "off the top");
    /* a long line through the area: cut to the band around it */
    fmrb_g3d_point(&xf, -100000, 0, 200, &a);
    fmrb_g3d_point(&xf, 100000, 0, 200, &b);
    CHECK(fmrb_g3d_line(&xf, &a, &b, 426, 240, l) && l[0] == -512 && l[2] == 425 + 512 && l[1] == 96,
          "band: %d %d", l[0], l[2]);
    /* no area: +-8192 */
    CHECK(fmrb_g3d_line(&xf, &a, &b, 0, 0, l) && l[0] == -8192 && l[2] == 8192, "free band: %d %d", l[0], l[2]);
    /* huge numbers do not overflow (the sanitizer watches) */
    fmrb_g3d_point(&xf, 2000000000, -2000000000, 13, &a);
    fmrb_g3d_point(&xf, -2000000000, 2000000000, 2000000000, &b);
    (void)fmrb_g3d_line(&xf, &a, &b, 426, 240, l);
    int32_t big[FMRB_G3D_CAM_INTS] = { -2000000000, 2000000000, -2000000000, 7, 9, 11, 32767, 0, 0, 1, 0 };
    int32_t pose[FMRB_G3D_POSE_INTS] = { 2000000000, -2000000000, 2000000000, 3, 5, 7, 65535, -1 };
    fmrb_g3d_setup(&xf, big, pose);
    fmrb_g3d_point(&xf, 2147483647, -2147483647, 2147483647, &a);
    fmrb_g3d_point(&xf, -2147483647, 0, 1, &b);
    (void)fmrb_g3d_line(&xf, &a, &b, 640, 360, l);
}

/* ---- the boundary -------------------------------------------------------- */

/* a cube of side 2s around the origin: 8 points, 12 lines */
static void cube(uint8_t *pts, uint8_t *edges, int32_t s)
{
    for (int i = 0; i < 8; i++) {
        put32(pts + 12 * i, (i & 1) ? s : -s);
        put32(pts + 12 * i + 4, (i & 2) ? s : -s);
        put32(pts + 12 * i + 8, (i & 4) ? s : -s);
    }
    static const uint8_t e[24] = { 0, 1, 2, 3, 4, 5, 6, 7, 0, 2, 1, 3, 4, 6, 5, 7, 0, 4, 1, 5, 2, 6, 3, 7 };
    for (int i = 0; i < 24; i++) {
        edges[2 * i] = e[i];
        edges[2 * i + 1] = 0;
    }
}

static void pose_at(uint8_t *p, int32_t x, int32_t y, int32_t z, int32_t yaw, int32_t scale, int32_t color)
{
    const int32_t v[FMRB_G3D_POSE_INTS] = { x, y, z, yaw, 0, 0, scale, color };
    for (int i = 0; i < FMRB_G3D_POSE_INTS; i++) put32(p + 4 * i, v[i]);
}

static void test_mesh(void)
{
    uint8_t cam[44], pts[96], edges[48], pose[32];
    uint8_t white = 0xFF;
    pack_cam(cam, CAM0);
    cube(pts, edges, 20);

    /* in front, every angle: the 12 lines in one command */
    for (int yaw = 0; yaw < 1024; yaw += 37) {
        reset();
        pose_at(pose, 0, 0, 300, yaw, 256, -1);
        int32_t n = fmrb_bnd_gfx_draw_mesh_raw(0, cam, 44, pts, 96, edges, 48, &white, 1, pose, 32);
        CHECK(n == 12 && lines_out == 12 && calls == 1, "cube at yaw %d: %d lines, %d calls", yaw, n, calls);
    }
    /* scale 2x: the front face twice as wide */
    reset();
    pose_at(pose, 0, 0, 300, 0, 512, -1);
    fmrb_bnd_gfx_draw_mesh_raw(0, cam, 44, pts, 96, edges, 48, &white, 1, pose, 32);
    /* line 0: (-40,-40,260)-(40,-40,260) after scaling; its x from 213 - 40*220/260 */
    CHECK(got[0][0] == 213 - 40 * 220 / 260 && got[0][2] == 213 + 40 * 220 / 260, "2x: %d %d", got[0][0], got[0][2]);
    /* behind the camera: nothing */
    reset();
    pose_at(pose, 0, 0, -300, 0, 256, -1);
    CHECK(fmrb_bnd_gfx_draw_mesh_raw(0, cam, 44, pts, 96, edges, 48, &white, 1, pose, 32) == 0 && calls == 0,
          "behind");
    /* across the near plane (z -8..32): the near face is not drawn, the 4
       lines along z are cut at 12; the top ones and the far face's top
       (y 20: above the area, cy 96) are off the area: 3 + 2 */
    reset();
    pose_at(pose, 0, 0, 12, 0, 256, -1);
    int32_t n = fmrb_bnd_gfx_draw_mesh_raw(0, cam, 44, pts, 96, edges, 48, &white, 1, pose, 32);
    CHECK(n == 5, "across near: %d", n);
    /* off the screen to the side */
    reset();
    pose_at(pose, 5000, 0, 300, 0, 256, -1);
    CHECK(fmrb_bnd_gfx_draw_mesh_raw(0, cam, 44, pts, 96, edges, 48, &white, 1, pose, 32) == 0, "off screen");
    /* a color a line, and the color of the call over it */
    uint8_t cols[12];
    for (int i = 0; i < 12; i++) cols[i] = (uint8_t)(i + 1);
    reset();
    pose_at(pose, 0, 0, 300, 0, 256, -1);
    fmrb_bnd_gfx_draw_mesh_raw(0, cam, 44, pts, 96, edges, 48, cols, 12, pose, 32);
    CHECK(got_col[5] == 6 && last_colors_len == 12, "a color a line");
    reset();
    pose_at(pose, 0, 0, 300, 0, 256, 0x1C);
    fmrb_bnd_gfx_draw_mesh_raw(0, cam, 44, pts, 96, edges, 48, cols, 12, pose, 32);
    CHECK(got_col[5] == 0x1C && last_colors_len == 1, "the call's color");
    /* bad shapes */
    CHECK(fmrb_bnd_gfx_draw_mesh_raw(0, cam, 40, pts, 96, edges, 48, &white, 1, pose, 32) == FMRB_BOUNDARY_ERR_ARG,
          "short cam");
    CHECK(fmrb_bnd_gfx_draw_mesh_raw(0, cam, 44, pts, 95, edges, 48, &white, 1, pose, 32) == FMRB_BOUNDARY_ERR_ARG,
          "points");
    CHECK(fmrb_bnd_gfx_draw_mesh_raw(0, cam, 44, pts, 96, edges, 48, cols, 11, pose, 32) == FMRB_BOUNDARY_ERR_ARG,
          "colors");
    uint8_t bad[48];
    memcpy(bad, edges, 48);
    bad[0] = 8;  /* a point that is not there: the line is left out */
    reset();
    CHECK(fmrb_bnd_gfx_draw_mesh_raw(0, cam, 44, pts, 96, bad, 48, &white, 1, pose, 32) == 11, "index past");
}

static void test_lines3d(void)
{
    uint8_t cam[44];
    pack_cam(cam, CAM0);
    /* a ground grid: 21 lines across, 21 along, y = -60 */
    static uint8_t buf[42 * 24];
    int k = 0;
    for (int i = 0; i <= 20; i++, k++) {
        const int32_t v[6] = { -480, -60, 60 * (i + 1), 480, -60, 60 * (i + 1) };
        for (int j = 0; j < 6; j++) put32(buf + 24 * k + 4 * j, v[j]);
    }
    for (int i = 0; i <= 20; i++, k++) {
        const int32_t v[6] = { -480 + 48 * i, -60, 12, -480 + 48 * i, -60, 1500 };
        for (int j = 0; j < 6; j++) put32(buf + 24 * k + 4 * j, v[j]);
    }
    uint8_t c = 0x0C;
    reset();
    int32_t n = fmrb_bnd_gfx_draw_lines3d_raw(0, cam, 44, buf, 24 * k, &c, 1);
    /* the nearest line across (z 60) is below the area (y 316); the rest
       are drawn, those near the camera reaching past the sides: 41 lines,
       in commands of 17 */
    CHECK(n == 41 && lines_out == 41 && calls == 3, "grid: %d lines in %d commands", n, calls);
    CHECK(fmrb_bnd_gfx_draw_lines3d_raw(0, cam, 44, buf, 23, &c, 1) == FMRB_BOUNDARY_ERR_ARG, "not 6 a line");

    /* project3d_raw */
    uint8_t out[8];
    CHECK(fmrb_bnd_gfx_project3d_raw(cam, 44, 100, 50, 200, out, 8) == 8 && out[0] == 323 % 256 && out[1] == 1 &&
              out[4] == 41,
          "project3d_raw");
    CHECK(fmrb_bnd_gfx_project3d_raw(cam, 44, 0, 0, 0, out, 8) == FMRB_BOUNDARY_NONE, "project3d_raw behind");
}

int main(void)
{
    test_sin();
    test_project();
    test_lines();
    test_mesh();
    test_lines3d();
    if (fails) {
        printf("gfx3d: %d FAILED\n", fails);
        return 1;
    }
    printf("gfx3d: ok\n");
    return 0;
}
