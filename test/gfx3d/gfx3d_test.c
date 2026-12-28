/*
 * Host test of the integer 3D (components/fmrb_gfx/fmrb_gfx3d.c) and the
 * boundary's draw_mesh_raw / draw_lines3d_raw / fill_mesh_raw / project3d_raw
 * (main/app/fmrb_boundary_gfx3d.c), with draw_lines_raw and the drawer's
 * area stood in here: the projection, the cuts at the near and far planes
 * and at the area, the counts and the commands the lines go out in; the
 * fog's colors, the faces' fronts and the bounding sphere (L4); the filled
 * faces, their order, cuts and light (L5).
 * Built with -fsanitize=undefined, which also catches an overflow.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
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

static int tris_out;
static int16_t tri[8192][6];
static uint8_t tri_col[8192];

int32_t fmrb_bnd_gfx_fill_triangles_raw(int32_t gfx, const uint8_t *coords, int32_t coords_len,
                                        const uint8_t *colors, int32_t colors_len)
{
    (void)gfx;
    const int n = coords_len / 12;
    calls++;
    last_colors_len = colors_len;
    for (int i = 0; i < n; i++, tris_out++) {
        for (int j = 0; j < 6; j++) {
            tri[tris_out][j] = (int16_t)(coords[12 * i + 2 * j] | (coords[12 * i + 2 * j + 1] << 8));
        }
        tri_col[tris_out] = colors_len == 1 ? colors[0] : colors[i];
    }
    return n;
}

static void reset(void) { calls = 0; lines_out = 0; tris_out = 0; }

static void put32(uint8_t *p, int32_t v)
{
    for (int i = 0; i < 4; i++) p[i] = (uint8_t)((uint32_t)v >> (8 * i));
}

static void pack_cam(uint8_t *c, const int32_t *v)
{
    for (int i = 0; i < FMRB_G3D_CAM_INTS; i++) put32(c + 4 * i, v[i]);
}

/* x y z yaw pitch roll focal cx cy near far fog_near fog_far fog_color fog_steps */
static const int32_t CAM0[FMRB_G3D_CAM_INTS] = { 0, 0, 0, 0, 0, 0, 220, 213, 96, 12, 2000, 0, 0, 0, 8 };
#define CAM_BYTES (4 * FMRB_G3D_CAM_INTS)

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
    CHECK(fmrb_g3d_line(&xf, &a, &b, 426, 240, l, NULL) && l[0] == 103 && l[1] == 96 && l[2] == 323 && l[3] == 96,
          "plain line %d %d %d %d", l[0], l[1], l[2], l[3]);

    /* across the near plane: cut at z = 12 */
    fmrb_g3d_point(&xf, 6, 0, -100, &a);
    fmrb_g3d_point(&xf, 6, 0, 100, &b);
    CHECK(fmrb_g3d_line(&xf, &a, &b, 426, 240, l, NULL) && l[0] == 213 + 6 * 220 / 12 && l[2] == 213 + 6 * 220 / 100,
          "cut at near: %d %d", l[0], l[2]);
    CHECK(fmrb_g3d_line(&xf, &b, &a, 426, 240, l, NULL) && l[2] == 213 + 6 * 220 / 12, "cut at near, reversed");
    /* all before it */
    fmrb_g3d_point(&xf, 6, 0, -100, &a);
    fmrb_g3d_point(&xf, 6, 0, 11, &b);
    CHECK(!fmrb_g3d_line(&xf, &a, &b, 426, 240, l, NULL), "all before near");
    /* past the far plane, and across it */
    fmrb_g3d_point(&xf, 0, 0, 2100, &a);
    fmrb_g3d_point(&xf, 10, 0, 3000, &b);
    CHECK(!fmrb_g3d_line(&xf, &a, &b, 426, 240, l, NULL), "all past far");
    fmrb_g3d_point(&xf, 1000, 0, 1000, &a);
    fmrb_g3d_point(&xf, 1000, 0, 3000, &b);
    CHECK(fmrb_g3d_line(&xf, &a, &b, 426, 240, l, NULL) && l[2] == 213 + 1000 * 220 / 2000, "cut at far: %d", l[2]);
    /* off the area: all to the right, all above */
    fmrb_g3d_point(&xf, 2000, 0, 200, &a);
    fmrb_g3d_point(&xf, 3000, 50, 300, &b);
    CHECK(!fmrb_g3d_line(&xf, &a, &b, 426, 240, l, NULL), "off to the right");
    fmrb_g3d_point(&xf, -10, 500, 200, &a);
    fmrb_g3d_point(&xf, 10, 600, 200, &b);
    CHECK(!fmrb_g3d_line(&xf, &a, &b, 426, 240, l, NULL), "off the top");
    /* a long line through the area: cut to the band around it */
    fmrb_g3d_point(&xf, -100000, 0, 200, &a);
    fmrb_g3d_point(&xf, 100000, 0, 200, &b);
    CHECK(fmrb_g3d_line(&xf, &a, &b, 426, 240, l, NULL) && l[0] == -512 && l[2] == 425 + 512 && l[1] == 96,
          "band: %d %d", l[0], l[2]);
    /* no area: +-8192 */
    CHECK(fmrb_g3d_line(&xf, &a, &b, 0, 0, l, NULL) && l[0] == -8192 && l[2] == 8192, "free band: %d %d", l[0], l[2]);
    /* huge numbers do not overflow (the sanitizer watches) */
    fmrb_g3d_point(&xf, 2000000000, -2000000000, 13, &a);
    fmrb_g3d_point(&xf, -2000000000, 2000000000, 2000000000, &b);
    (void)fmrb_g3d_line(&xf, &a, &b, 426, 240, l, NULL);
    int32_t big[FMRB_G3D_CAM_INTS] = { -2000000000, 2000000000, -2000000000, 7, 9, 11, 32767, 0, 0, 1, 0 };
    int32_t pose[FMRB_G3D_POSE_INTS] = { 2000000000, -2000000000, 2000000000, 3, 5, 7, 65535, -1 };
    fmrb_g3d_setup(&xf, big, pose);
    fmrb_g3d_point(&xf, 2147483647, -2147483647, 2147483647, &a);
    fmrb_g3d_point(&xf, -2147483647, 0, 1, &b);
    (void)fmrb_g3d_line(&xf, &a, &b, 640, 360, l, NULL);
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
    uint8_t cam[CAM_BYTES], pts[96], edges[48], pose[32];
    uint8_t white = 0xFF;
    pack_cam(cam, CAM0);
    cube(pts, edges, 20);

    /* in front, every angle: the 12 lines in one command */
    for (int yaw = 0; yaw < 1024; yaw += 37) {
        reset();
        pose_at(pose, 0, 0, 300, yaw, 256, -1);
        int32_t n = fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 96, edges, 48, &white, 1, NULL, 0, pose, 32);
        CHECK(n == 12 && lines_out == 12 && calls == 1, "cube at yaw %d: %d lines, %d calls", yaw, n, calls);
    }
    /* scale 2x: the front face twice as wide */
    reset();
    pose_at(pose, 0, 0, 300, 0, 512, -1);
    fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 96, edges, 48, &white, 1, NULL, 0, pose, 32);
    /* line 0: (-40,-40,260)-(40,-40,260) after scaling; its x from 213 - 40*220/260 */
    CHECK(got[0][0] == 213 - 40 * 220 / 260 && got[0][2] == 213 + 40 * 220 / 260, "2x: %d %d", got[0][0], got[0][2]);
    /* behind the camera: nothing */
    reset();
    pose_at(pose, 0, 0, -300, 0, 256, -1);
    CHECK(fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 96, edges, 48, &white, 1, NULL, 0, pose, 32) == 0 && calls == 0,
          "behind");
    /* across the near plane (z -8..32): the near face is not drawn, the 4
       lines along z are cut at 12; the top ones and the far face's top
       (y 20: above the area, cy 96) are off the area: 3 + 2 */
    reset();
    pose_at(pose, 0, 0, 12, 0, 256, -1);
    int32_t n = fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 96, edges, 48, &white, 1, NULL, 0, pose, 32);
    CHECK(n == 5, "across near: %d", n);
    /* off the screen to the side */
    reset();
    pose_at(pose, 5000, 0, 300, 0, 256, -1);
    CHECK(fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 96, edges, 48, &white, 1, NULL, 0, pose, 32) == 0, "off screen");
    /* a color a line, and the color of the call over it */
    uint8_t cols[12];
    for (int i = 0; i < 12; i++) cols[i] = (uint8_t)(i + 1);
    reset();
    pose_at(pose, 0, 0, 300, 0, 256, -1);
    fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 96, edges, 48, cols, 12, NULL, 0, pose, 32);
    CHECK(got_col[5] == 6 && last_colors_len == 12, "a color a line");
    reset();
    pose_at(pose, 0, 0, 300, 0, 256, 0x1C);
    fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 96, edges, 48, cols, 12, NULL, 0, pose, 32);
    CHECK(got_col[5] == 0x1C && last_colors_len == 1, "the call's color");
    /* bad shapes */
    CHECK(fmrb_bnd_gfx_draw_mesh_raw(0, cam, 40, pts, 96, edges, 48, &white, 1, NULL, 0, pose, 32) == FMRB_BOUNDARY_ERR_ARG,
          "short cam");
    CHECK(fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 95, edges, 48, &white, 1, NULL, 0, pose, 32) == FMRB_BOUNDARY_ERR_ARG,
          "points");
    CHECK(fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 96, edges, 48, cols, 11, NULL, 0, pose, 32) == FMRB_BOUNDARY_ERR_ARG,
          "colors");
    uint8_t bad[48];
    memcpy(bad, edges, 48);
    bad[0] = 8;  /* a point that is not there: the line is left out */
    reset();
    CHECK(fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 96, bad, 48, &white, 1, NULL, 0, pose, 32) == 11, "index past");
}

static void test_lines3d(void)
{
    uint8_t cam[CAM_BYTES];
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
    int32_t n = fmrb_bnd_gfx_draw_lines3d_raw(0, cam, CAM_BYTES, buf, 24 * k, &c, 1);
    /* the nearest line across (z 60) is below the area (y 316); the rest
       are drawn, those near the camera reaching past the sides: 41 lines,
       in commands of 17 */
    CHECK(n == 41 && lines_out == 41 && calls == 3, "grid: %d lines in %d commands", n, calls);
    CHECK(fmrb_bnd_gfx_draw_lines3d_raw(0, cam, CAM_BYTES, buf, 23, &c, 1) == FMRB_BOUNDARY_ERR_ARG, "not 6 a line");

    /* project3d_raw */
    uint8_t out[8];
    CHECK(fmrb_bnd_gfx_project3d_raw(cam, CAM_BYTES, 100, 50, 200, out, 8) == 8 && out[0] == 323 % 256 && out[1] == 1 &&
              out[4] == 41,
          "project3d_raw");
    CHECK(fmrb_bnd_gfx_project3d_raw(cam, CAM_BYTES, 0, 0, 0, out, 8) == FMRB_BOUNDARY_NONE, "project3d_raw behind");
}

/* ---- L4: fog, faces, the bounding sphere ---------------------------------- */

static void test_fog(void)
{
    CHECK(fmrb_g3d_mix332(0xFF, 0x00, 0, 8) == 0xFF, "level 0 keeps the color");
    CHECK(fmrb_g3d_mix332(0xFF, 0x00, 8, 8) == 0x00, "the last level is the fog");
    CHECK(fmrb_g3d_mix332(0xFF, 0x00, 4, 8) == 0x92, "half: %02x", fmrb_g3d_mix332(0xFF, 0x00, 4, 8));
    CHECK(fmrb_g3d_mix332(0xE0, 0x03, 2, 4) == 0x82, "red to blue half: %02x", fmrb_g3d_mix332(0xE0, 0x03, 2, 4));
    int32_t c[FMRB_G3D_CAM_INTS];
    memcpy(c, CAM0, sizeof(c));
    fmrb_g3d_xf_t xf;
    fmrb_g3d_setup(&xf, c, NULL);
    CHECK(!fmrb_g3d_fog_on(&xf) && fmrb_g3d_fog(&xf, 16 * 5000, 0xFF) == 0xFF, "no fog by default");
    c[FMRB_G3D_CAM_FOG_NEAR] = 100;
    c[FMRB_G3D_CAM_FOG_FAR] = 500;
    c[FMRB_G3D_CAM_FOG_STEPS] = 4;
    fmrb_g3d_setup(&xf, c, NULL);
    CHECK(fmrb_g3d_fog_on(&xf), "fog on");
    CHECK(fmrb_g3d_fog(&xf, 16 * 100, 0xFF) == 0xFF, "before fog_near");
    CHECK(fmrb_g3d_fog(&xf, 16 * 300, 0xFF) == fmrb_g3d_mix332(0xFF, 0, 2, 4), "halfway: level 2");
    CHECK(fmrb_g3d_fog(&xf, 16 * 600, 0xFF) == 0x00, "past fog_far");

    /* the cube: per-line colors, the far face darker than the near one */
    uint8_t cam[CAM_BYTES], pts[96], edges[48], pose[32];
    uint8_t white = 0xFF;
    c[FMRB_G3D_CAM_FOG_NEAR] = 250;
    c[FMRB_G3D_CAM_FOG_FAR] = 400;
    c[FMRB_G3D_CAM_FOG_STEPS] = 8;
    pack_cam(cam, c);
    cube(pts, edges, 20);
    reset();
    pose_at(pose, 0, 0, 300, 0, 256, -1);
    int32_t n = fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 96, edges, 48, &white, 1, NULL, 0, pose, 32);
    CHECK(n == 12 && calls == 1 && last_colors_len == 12, "fogged cube: %d lines, %d colors", n, last_colors_len);
    /* line 0 is on the near face (z 280: level 1), line 2 on the far face (z 320: level 3) */
    CHECK(got_col[0] == fmrb_g3d_mix332(0xFF, 0, 1, 8) && got_col[2] == fmrb_g3d_mix332(0xFF, 0, 3, 8),
          "near and far colors: %02x %02x", got_col[0], got_col[2]);
    /* the grid of draw_lines3d: 41 lines, now 15 a command */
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
    uint8_t col = 0x1C;
    reset();
    n = fmrb_bnd_gfx_draw_lines3d_raw(0, cam, CAM_BYTES, buf, 24 * k, &col, 1);
    CHECK(n == 41 && calls == 3 && last_colors_len == 11, "fogged grid: %d in %d commands", n, calls);
}

/* the cube's six faces, counter-clockwise from outside (cube(): bit 0 x,
   bit 1 y, bit 2 z) */
static const uint16_t CUBE_FACES[6][4] = {
    { 0, 1, 3, 2 }, { 4, 6, 7, 5 }, { 4, 0, 2, 6 }, { 1, 5, 7, 3 }, { 0, 4, 5, 1 }, { 2, 3, 7, 6 },
};

static int32_t cube_cull(const uint8_t *pts, const uint8_t *edges, int faces, uint8_t *out, int32_t size)
{
    uint8_t f[6 * 10];
    int at = 0;
    for (int i = 0; i < faces; i++) {
        f[at++] = 4;
        f[at++] = 0;
        for (int j = 0; j < 4; j++) {
            f[at++] = (uint8_t)CUBE_FACES[i][j];
            f[at++] = 0;
        }
    }
    return fmrb_g3d_cull_build(pts, 8, edges, 12, f, at, out, size);
}

static void test_faces(void)
{
    uint8_t pts[96], edges[48], pose[32], cam[CAM_BYTES];
    uint8_t white = 0xFF;
    cube(pts, edges, 20);
    pack_cam(cam, CAM0);

    /* a face's plane: the square at z = -20 faces -z */
    int32_t pl[FMRB_G3D_FACE_INTS];
    const uint8_t idx[8] = { 0, 0, 1, 0, 3, 0, 2, 0 };
    fmrb_g3d_face_plane(pts, 8, idx, 4, pl);
    CHECK(pl[0] == 0 && pl[1] == 0 && pl[2] == -16384, "front normal: %d %d %d", pl[0], pl[1], pl[2]);
    const int64_t before[3] = { 0, 0, -100 * 16 }, behind[3] = { 0, 0, 100 * 16 }, on[3] = { 5 * 16, 0, -20 * 16 };
    CHECK(fmrb_g3d_face_front(pl, before) && !fmrb_g3d_face_front(pl, behind) && !fmrb_g3d_face_front(pl, on),
          "front, back, edge-on");
    /* three points on a line: no front, always shown */
    const uint8_t flat[6] = { 0, 0, 1, 0, 0, 0 };
    fmrb_g3d_face_plane(pts, 8, flat, 3, pl);
    CHECK(fmrb_g3d_face_front(pl, behind), "a flat face is always shown");

    /* the cull data of the cube with its faces */
    uint8_t cull[20 + 6 * 20 + 12 * 4];
    CHECK(cube_cull(pts, edges, 6, cull, (int32_t)sizeof(cull)) == (int32_t)sizeof(cull), "cull size");
    CHECK(cube_cull(pts, edges, 6, cull, (int32_t)sizeof(cull) - 1) == -1, "short out");
    int32_t sphere[4];
    fmrb_g3d_bound(pts, 8, sphere);
    CHECK(sphere[0] == 0 && sphere[1] == 0 && sphere[2] == 0 && sphere[3] == 35, "sphere r %d", sphere[3]);
    /* every line is between two faces */
    for (int e = 0; e < 12; e++) {
        const uint8_t *ef = cull + 20 + 6 * 20 + 4 * e;
        CHECK((ef[0] | (ef[1] << 8)) < 6 && (ef[2] | (ef[3] << 8)) < 6, "line %d has two faces", e);
    }

    /* straight ahead only the near face shows: its 4 lines */
    reset();
    pose_at(pose, 0, 0, 300, 0, 256, -1);
    int32_t n = fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 96, edges, 48, &white, 1, cull,
                                           (int32_t)sizeof(cull), pose, 32);
    CHECK(n == 4, "near face only: %d", n);
    /* turned 45 degrees and seen from above-right: three faces, 9 lines */
    pose_at(pose, 100, -100, 300, 128, 256, -1);
    n = fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 96, edges, 48, &white, 1, cull, (int32_t)sizeof(cull),
                                   pose, 32);
    CHECK(n == 9, "three faces: %d", n);
    /* the camera inside: every face is turned away */
    pose_at(pose, 0, 0, 5, 0, 256, -1);
    n = fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 96, edges, 48, &white, 1, cull, (int32_t)sizeof(cull),
                                   pose, 32);
    CHECK(n == 0, "inside: %d", n);
    /* scale 0: no front can be told, all drawn as before */
    uint8_t c0[20];
    memcpy(c0, cull, 20);
    put32(c0 + 16, 0);
    pose_at(pose, 0, 0, 300, 0, 0, -1);
    const int32_t a = fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 96, edges, 48, &white, 1, cull,
                                                 (int32_t)sizeof(cull), pose, 32);
    const int32_t b = fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 96, edges, 48, &white, 1, NULL, 0, pose, 32);
    CHECK(a == b, "scale 0: %d %d", a, b);
    /* only the near face given: the lines on it follow it, the others are drawn */
    uint8_t one[20 + 20 + 12 * 4];
    CHECK(cube_cull(pts, edges, 1, one, (int32_t)sizeof(one)) == (int32_t)sizeof(one), "one face");
    pose_at(pose, 0, 0, 300, 512, 256, -1);  /* turned round: the face is at the back */
    n = fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 96, edges, 48, &white, 1, one, (int32_t)sizeof(one),
                                   pose, 32);
    CHECK(n == 8, "one face turned away: %d", n);
    /* bad cull data */
    CHECK(fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 96, edges, 48, &white, 1, cull, 19, pose, 32) ==
              FMRB_BOUNDARY_ERR_ARG,
          "short cull");
    CHECK(fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 96, edges, 48, &white, 1, cull, (int32_t)sizeof(cull) - 4,
                                     pose, 32) == FMRB_BOUNDARY_ERR_ARG,
          "cull size");
    uint8_t badf[6] = { 2, 0, 0, 0, 1, 0 };
    CHECK(fmrb_g3d_cull_build(pts, 8, edges, 12, badf, 6, cull, (int32_t)sizeof(cull)) == -1, "a face of 2");
}

static void test_sphere(void)
{
    uint8_t pts[96], edges[48], pose[32], cam[CAM_BYTES];
    uint8_t white = 0xFF;
    cube(pts, edges, 20);
    uint8_t cull[20];
    CHECK(fmrb_g3d_cull_build(pts, 8, edges, 12, NULL, 0, cull, 20) == 20, "cull without faces");
    int32_t c[FMRB_G3D_CAM_INTS];
    memcpy(c, CAM0, sizeof(c));
    /* well off: nothing worked out */
    pack_cam(cam, c);
    reset();
    pose_at(pose, 5000, 0, 300, 0, 256, -1);
    CHECK(fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 96, edges, 48, &white, 1, cull, 20, pose, 32) == 0 &&
              calls == 0,
          "off to the side");
    /* the same count with and without the sphere, all over and round the
       edges of the view, turned, scaled, with the camera turned */
    int checked = 0, culled = 0;
    for (int cy = 0; cy < 3; cy++) {
        c[FMRB_G3D_CAM_YAW] = cy * 100 - 100;
        c[FMRB_G3D_CAM_PITCH] = cy * 40 - 40;
        pack_cam(cam, c);
        fmrb_g3d_xf_t xf;
        fmrb_g3d_setup(&xf, c, NULL);
        for (int32_t z = -400; z <= 2400; z += 70) {
            for (int32_t x = -1500; x <= 1500; x += 45) {
                for (int32_t y = -600; y <= 600; y += 150) {
                    const int32_t yaw = (x + y + z) & 1023;
                    const int32_t scale = 128 + ((x * 7 + z) & 511);
                    pose_at(pose, x, y, z, yaw, scale, -1);
                    reset();
                    const int32_t a = fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 96, edges, 48, &white, 1,
                                                                 cull, 20, pose, 32);
                    const int sent = lines_out;
                    reset();
                    const int32_t b = fmrb_bnd_gfx_draw_mesh_raw(0, cam, CAM_BYTES, pts, 96, edges, 48, &white, 1,
                                                                 NULL, 0, pose, 32);
                    CHECK(a == b && sent == lines_out, "sphere at %d %d %d cam %d: %d, without %d", x, y, z, cy, a, b);
                    checked++;
                    if (a == 0) culled++;
                }
            }
        }
    }
    CHECK(culled > checked / 4 && culled < checked, "culled %d of %d", culled, checked);
    /* a large shape: the radius does not overflow */
    uint8_t big[24];
    put32(big, -2147483647);
    put32(big + 4, 2147483647);
    put32(big + 8, -2147483647);
    put32(big + 12, 2147483647);
    put32(big + 16, -2147483647);
    put32(big + 20, 2147483647);
    int32_t s[4];
    fmrb_g3d_bound(big, 2, s);
    CHECK(s[3] == INT32_MAX, "big radius %d", s[3]);
}

/* ---- L5: filled faces ----------------------------------------------------- */

/* the area of the triangles from first to last, twice, and the box round them */
static int64_t area2(int first, int last, int32_t box[4])
{
    int64_t sum = 0;
    box[0] = box[1] = 1 << 30;
    box[2] = box[3] = -(1 << 30);
    for (int i = first; i < last; i++) {
        const int16_t *t = tri[i];
        const int64_t a = (int64_t)(t[2] - t[0]) * (t[5] - t[1]) - (int64_t)(t[4] - t[0]) * (t[3] - t[1]);
        sum += a < 0 ? -a : a;
        for (int j = 0; j < 6; j += 2) {
            if (t[j] < box[0]) box[0] = t[j];
            if (t[j] > box[2]) box[2] = t[j];
            if (t[j + 1] < box[1]) box[1] = t[j + 1];
            if (t[j + 1] > box[3]) box[3] = t[j + 1];
        }
    }
    return sum;
}

static int32_t pack_faces(uint8_t *out, const uint16_t *f, int count, int corners)
{
    int32_t at = 0;
    for (int i = 0; i < count; i++) {
        out[at++] = (uint8_t)corners;
        out[at++] = (uint8_t)(corners >> 8);
        for (int j = 0; j < corners; j++, f++) {
            out[at++] = (uint8_t)*f;
            out[at++] = (uint8_t)(*f >> 8);
        }
    }
    return at;
}

static uint8_t f_cam[CAM_BYTES], f_pose[32], f_light[20];

static int32_t fill(const uint8_t *pts, int np, const uint8_t *faces, int32_t faces_len, const uint8_t *cols,
                    int32_t ncols, const uint8_t *cull, int32_t cull_len, int32_t light_len)
{
    reset();
    return fmrb_bnd_gfx_fill_mesh_raw(0, f_cam, CAM_BYTES, pts, 12 * np, faces, faces_len, cols, ncols, cull, cull_len,
                                      f_pose, 32, f_light, light_len);
}

static void set_light(int32_t x, int32_t y, int32_t z, int32_t dark, int32_t steps)
{
    const int32_t v[5] = { x, y, z, dark, steps };
    for (int i = 0; i < 5; i++) put32(f_light + 4 * i, v[i]);
}

static void test_fill_cube(void)
{
    uint8_t pts[96], edges[48], faces[60], cull[20 + 6 * 20 + 12 * 4];
    const uint8_t white = 0xFF;
    int32_t box[4];
    cube(pts, edges, 20);
    const int32_t fl = pack_faces(faces, &CUBE_FACES[0][0], 6, 4);
    const int32_t cl = fmrb_g3d_cull_build(pts, 8, edges, 12, faces, fl, cull, (int32_t)sizeof(cull));
    CHECK(cl == (int32_t)sizeof(cull), "cull");
    pack_cam(f_cam, CAM0);

    /* straight ahead: the near face, a square of 2 triangles */
    pose_at(f_pose, 0, 0, 300, 0, 256, -1);
    int32_t n = fill(pts, 8, faces, fl, &white, 1, cull, cl, 0);
    const int32_t side = 2 * (20 * 220 / 280);
    CHECK(n == 2 && tris_out == 2 && calls == 1, "near face: %d", n);
    CHECK(area2(0, 2, box) == 2 * side * side && box[2] - box[0] == side, "its area");
    /* three faces: 6 triangles, in one command, each face its own color */
    pose_at(f_pose, 100, -100, 300, 128, 256, -1);
    n = fill(pts, 8, faces, fl, &white, 1, cull, cl, 0);
    CHECK(n == 6 && calls == 1 && last_colors_len == 6, "three faces: %d", n);
    CHECK(tri_col[0] == tri_col[1] && tri_col[2] == tri_col[3] && tri_col[4] == tri_col[5] &&
              tri_col[0] != tri_col[2] && tri_col[2] != tri_col[4] && tri_col[0] != tri_col[4],
          "a color a face: %02x %02x %02x", tri_col[0], tri_col[2], tri_col[4]);
    /* the farthest first: this one's faces by the depth of their middles */
    fmrb_g3d_xf_t xf;
    int32_t ps[8];
    for (int i = 0; i < 8; i++) {
        const uint8_t *p = f_pose + 4 * i;
        ps[i] = (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
    }
    fmrb_g3d_setup(&xf, CAM0, ps);
    uint8_t each[6];
    for (int i = 0; i < 6; i++) each[i] = (uint8_t)(i + 1);
    set_light(0, 0, 0, 64, 8);
    n = fill(pts, 8, faces, fl, each, 6, cull, cl, 20);
    int32_t before = INT32_MAX;
    for (int i = 0; i < n; i += 2) {
        const int32_t z = fmrb_g3d_face_depth(&xf, pts, faces + 10 * (tri_col[i] - 1) + 2, 4);
        CHECK(z <= before, "order: face %d", tri_col[i]);
        before = z;
    }
    /* no light and one color: one color a command; the call's color */
    n = fill(pts, 8, faces, fl, &white, 1, cull, cl, 20);
    CHECK(n == 6 && last_colors_len == 1 && tri_col[0] == 0xFF, "no light");
    pose_at(f_pose, 0, 0, 300, 0, 256, 0x1C);
    fill(pts, 8, faces, fl, each, 6, cull, cl, 20);
    CHECK(last_colors_len == 1 && tri_col[0] == 0x1C, "the call's color");
    /* behind, off the side, scale 0, the camera inside */
    pose_at(f_pose, 0, 0, -300, 0, 256, -1);
    CHECK(fill(pts, 8, faces, fl, &white, 1, cull, cl, 0) == 0 && calls == 0, "behind");
    pose_at(f_pose, 5000, 0, 300, 0, 256, -1);
    CHECK(fill(pts, 8, faces, fl, &white, 1, cull, cl, 0) == 0 && calls == 0, "off");
    pose_at(f_pose, 0, 0, 300, 0, 0, -1);
    CHECK(fill(pts, 8, faces, fl, &white, 1, cull, cl, 0) == 0, "scale 0");
    pose_at(f_pose, 0, 0, 5, 0, 256, -1);
    CHECK(fill(pts, 8, faces, fl, &white, 1, cull, cl, 0) == 0, "inside");

    /* bad data */
    pose_at(f_pose, 0, 0, 300, 0, 256, -1);
    CHECK(fill(pts, 7, faces, fl, &white, 1, cull, cl, 0) == FMRB_BOUNDARY_ERR_ARG, "a point past");
    CHECK(fill(pts, 8, faces, fl - 2, &white, 1, cull, cl, 0) == FMRB_BOUNDARY_ERR_ARG, "short faces");
    CHECK(fill(pts, 8, faces, fl, each, 5, cull, cl, 0) == FMRB_BOUNDARY_ERR_ARG, "colors");
    CHECK(fill(pts, 8, faces, fl, &white, 1, cull, 100, 0) == FMRB_BOUNDARY_ERR_ARG, "short cull");
    CHECK(fill(pts, 8, faces, fl, &white, 1, cull, cl, 12) == FMRB_BOUNDARY_ERR_ARG, "short light");
}

static void test_light(void)
{
    const int32_t pose[8] = { 0, 0, 0, 0, 0, 0, 256, -1 };
    const int32_t to[5] = { 16384, 0, 0, 0, 0 }, side[5] = { 0, 16384, 0, 0, 0 }, away[5] = { -16384, 0, 0, 0, 0 };
    fmrb_g3d_light_t l;
    const int32_t light[5] = { 5, 0, 0, 64, 8 };
    fmrb_g3d_light_setup(&l, light, pose);
    CHECK(l.n[0] >= 16380 && l.n[0] <= 16388, "one long: %d", l.n[0]);
    CHECK(fmrb_g3d_shade(&l, to, 0xFF) == 0xFF, "turned to the light");
    CHECK(fmrb_g3d_shade(&l, side, 0xFF) == fmrb_g3d_mix332(0xFF, 0, 3, 8), "across it");
    CHECK(fmrb_g3d_shade(&l, away, 0xFF) == fmrb_g3d_mix332(0xFF, 0, 6, 8), "turned away: a quarter left");
    /* the shape turned a quarter: its +x now looks down -z */
    int32_t turned[8];
    memcpy(turned, pose, sizeof(turned));
    turned[FMRB_G3D_POSE_YAW] = 256;
    const int32_t near_side[5] = { 0, 0, -2000000000, 0, 8 };
    fmrb_g3d_light_setup(&l, near_side, turned);
    CHECK(fmrb_g3d_shade(&l, to, 0xFF) == 0xFF && fmrb_g3d_shade(&l, away, 0xFF) == 0, "turned with the shape");
    const int32_t huge[5] = { INT32_MIN, INT32_MIN, INT32_MAX, 1000, 1000 };
    fmrb_g3d_light_setup(&l, huge, turned);
    CHECK(fmrb_g3d_shade(&l, away, 0xE0) == 0xE0, "dark 256: no shading");
    /* a dark blue does not become the see-through 0x01 */
    uint8_t pts[96], edges[48], faces[60], cull[20 + 6 * 20 + 12 * 4];
    const uint8_t blue = 0x03;
    cube(pts, edges, 20);
    const int32_t fl = pack_faces(faces, &CUBE_FACES[0][0], 6, 4);
    const int32_t cl = fmrb_g3d_cull_build(pts, 8, edges, 12, faces, fl, cull, (int32_t)sizeof(cull));
    pack_cam(f_cam, CAM0);
    pose_at(f_pose, 0, 0, 300, 0, 256, -1);
    set_light(0, 0, 1, 80, 8);  /* from behind it */
    CHECK(fill(pts, 8, faces, fl, &blue, 1, cull, cl, 20) == 2 && tri_col[0] == 0x02, "blue: %02x", tri_col[0]);
    /* the camera's fog, after the light */
    int32_t c[FMRB_G3D_CAM_INTS];
    memcpy(c, CAM0, sizeof(c));
    c[FMRB_G3D_CAM_FOG_NEAR] = 100;
    c[FMRB_G3D_CAM_FOG_FAR] = 200;
    c[FMRB_G3D_CAM_FOG_COLOR] = 0x92;
    pack_cam(f_cam, c);
    fill(pts, 8, faces, fl, &blue, 1, cull, cl, 20);
    CHECK(tri_col[0] == 0x92, "all fog: %02x", tri_col[0]);

    CHECK(fmrb_g3d_depth(CAM0, 500, -70, 300) == 300 && fmrb_g3d_depth(CAM0, 0, 0, -40) == -40, "depth");
    memcpy(c, CAM0, sizeof(c));
    c[FMRB_G3D_CAM_X] = 100;
    c[FMRB_G3D_CAM_YAW] = 256;
    CHECK(fmrb_g3d_depth(c, 350, 9, 9) == 250, "depth, the camera turned: %d", fmrb_g3d_depth(c, 350, 9, 9));
}

static void test_fill_cut(void)
{
    /* a square on the ground reaching from behind the camera to z 1000 */
    uint8_t pts[4 * 12], faces[10], cull[40];
    const int32_t v[12] = { -100, -60, -200, -100, -60, 1000, 100, -60, 1000, 100, -60, -200 };
    const uint16_t f[4] = { 3, 2, 1, 0 };
    const uint8_t white = 0xFF;
    int32_t box[4];
    for (int i = 0; i < 12; i++) put32(pts + 4 * i, v[i]);
    int32_t fl = pack_faces(faces, f, 1, 4);
    int32_t cl = fmrb_g3d_cull_build(pts, 4, NULL, 0, faces, fl, cull, 40);
    CHECK(cl == 40, "cull of a face without lines");
    pack_cam(f_cam, CAM0);
    pose_at(f_pose, 0, 0, 0, 0, 256, -1);
    int32_t n = fill(pts, 4, faces, fl, &white, 1, cull, cl, 0);
    /* cut at z 12, y goes to 96 + 60 * 220 / 12 = 1196: cut again to the band */
    area2(0, n, box);
    CHECK(n >= 2 && box[1] == 96 + 60 * 220 / 1000 && box[3] == 239 + 512 && box[0] >= -512 && box[2] <= 425 + 512,
          "ground: %d, %d %d %d %d", n, box[0], box[1], box[2], box[3]);
    /* the far plane */
    int32_t c[FMRB_G3D_CAM_INTS];
    memcpy(c, CAM0, sizeof(c));
    c[FMRB_G3D_CAM_FAR] = 500;
    pack_cam(f_cam, c);
    n = fill(pts, 4, faces, fl, &white, 1, cull, cl, 0);
    area2(0, n, box);
    CHECK(box[1] == 96 + 60 * 220 / 500, "far: %d", box[1]);
    /* anywhere and any way round: nothing past the band, nothing overflows */
    for (int32_t i = 0; i < 4000; i++) {
        const int32_t p[8] = { (i * 37) % 2000 - 1000, (i * 91) % 600 - 300, (i * 53) % 900 - 300, i * 7, i * 13, i * 29,
                               64 + (i * 977) % 60000, -1 };
        for (int j = 0; j < 8; j++) put32(f_pose + 4 * j, p[j]);
        n = fill(pts, 4, faces, fl, &white, 1, cull, cl, 0);
        CHECK(n == tris_out && n <= 8, "count %d", n);
        area2(0, n, box);
        if (n > 0) {
            CHECK(box[0] >= -512 && box[1] >= -512 && box[2] <= 425 + 512 && box[3] <= 239 + 512, "band at %d", i);
        }
    }
}

static void test_fill_round(void)
{
    /* a flat face of 50 corners (gone through in pieces) fills what a fan of
       its corners does */
    enum { N = 50 };
    static uint8_t pts[2 * N * 12];
    uint8_t faces[2 + 2 * N], cull[40];
    uint16_t f[N];
    const uint8_t white = 0xFF;
    int32_t box[4], xy[N][2];
    pack_cam(f_cam, CAM0);
    pose_at(f_pose, 0, 0, 220, 0, 256, -1);
    for (int i = 0; i < N; i++) {
        /* z 0 keeps 1 unit to 1 dot */
        const int32_t x = fmrb_g3d_cos(i * 1024 / N) * 80 / 16384, y = fmrb_g3d_sin(i * 1024 / N) * 80 / 16384;
        put32(pts + 12 * i, x);
        put32(pts + 12 * i + 4, y);
        put32(pts + 12 * i + 8, 0);
        xy[i][0] = x;
        xy[i][1] = y;
        f[i] = (uint16_t)i;
    }
    int32_t fl = pack_faces(faces, f, 1, N);
    int32_t cl = fmrb_g3d_cull_build(pts, N, NULL, 0, faces, fl, cull, 40);
    int32_t n = fill(pts, N, faces, fl, &white, 1, cull, cl, 0);
    int64_t want = 0;
    for (int i = 0; i < N; i++) {
        const int j = (i + 1) % N;
        want += (int64_t)xy[i][0] * xy[j][1] - (int64_t)xy[j][0] * xy[i][1];
    }
    CHECK(n > 40 && n <= N - 2 && area2(0, n, box) == want, "round: %d triangles, area %lld of %lld", n,
          (long long)area2(0, n, box), (long long)want);
    /* so far away that it has no size: still a dot */
    pose_at(f_pose, 0, 0, 1900, 0, 2, -1);
    CHECK(fill(pts, N, faces, fl, &white, 1, cull, cl, 0) >= 1, "a dot");

    /* 100 squares one behind the other, given in a mixed order: more than are
       sorted at a time, and all come, the farthest first */
    enum { M = 100 };
    static uint8_t many[M * 48], mf[M * 10], mc[20 + M * 20], cols[M];
    uint16_t idx[4 * M];
    for (int i = 0; i < M; i++) {
        const int32_t z = ((i * 37) % M) * 8;
        const int32_t q[12] = { -20, -20, z, 20, -20, z, 20, 20, z, -20, 20, z };
        for (int j = 0; j < 12; j++) put32(many + 48 * i + 4 * j, q[j]);
        for (int j = 0; j < 4; j++) idx[4 * i + j] = (uint16_t)(4 * i + j);
        cols[i] = (uint8_t)((i * 37) % M);
    }
    fl = pack_faces(mf, idx, M, 4);
    cl = fmrb_g3d_cull_build(many, 4 * M, NULL, 0, mf, fl, mc, (int32_t)sizeof(mc));
    pose_at(f_pose, 0, 0, 200, 0, 256, -1);
    set_light(0, 0, 0, 0, 1);
    n = fill(many, 4 * M, mf, fl, cols, M, mc, cl, 20);
    CHECK(n == 2 * M && calls == 20, "many: %d in %d", n, calls);
    for (int i = 0; i < n; i++) CHECK(tri_col[i] == M - 1 - i / 2, "many: %d is %d", i, tri_col[i]);
}

static void test_fill_shapes(void)
{
    /* two cubes, one through the other: the faces of both in one order */
    uint8_t pts[96], edges[48], faces[60], cull[20 + 6 * 20 + 12 * 4];
    uint8_t near_c[6], far_c[6];
    fmrb_g3d_face_ref_t refs[12];
    fmrb_g3d_shape_t s[2];
    cube(pts, edges, 20);
    const int32_t fl = pack_faces(faces, &CUBE_FACES[0][0], 6, 4);
    const int32_t cl = fmrb_g3d_cull_build(pts, 8, edges, 12, faces, fl, cull, (int32_t)sizeof(cull));
    pack_cam(f_cam, CAM0);
    set_light(0, 0, 0, 64, 8);
    for (int i = 0; i < 6; i++) {
        near_c[i] = (uint8_t)(0x10 + i);
        far_c[i] = (uint8_t)(0x20 + i);
    }
    memset(s, 0, sizeof(s));
    for (int i = 0; i < 2; i++) {
        s[i].points = pts;
        s[i].points_len = 96;
        s[i].faces = faces;
        s[i].faces_len = fl;
        s[i].fcolors = i ? far_c : near_c;
        s[i].fcolors_len = 6;
        s[i].cull = cull;
        s[i].cull_len = cl;
        const int32_t pose[8] = { 100 + 10 * i, -100, 300 + 6 * i, 128, 0, 0, 256, -1 };
        memcpy(s[i].pose, pose, sizeof(pose));
    }
    reset();
    int32_t n = fmrb_gfx3d_fill_shapes(0, f_cam, CAM_BYTES, s, 2, f_light, 20, refs, 12);
    CHECK(n == 12 && tris_out == 12 && calls == 2, "two cubes: %d in %d", n, calls);
    int32_t before = INT32_MAX;
    int turns = 0;
    for (int i = 0; i < n; i += 2) {
        const int which = tri_col[i] >= 0x20;
        const int32_t z = fmrb_g3d_face_depth(&s[which].xf, pts, faces + 10 * (tri_col[i] & 15) + 2, 4);
        CHECK(z <= before, "order: %02x", tri_col[i]);
        before = z;
        if (i > 0 && which != (tri_col[i - 2] >= 0x20)) turns++;
    }
    CHECK(turns >= 2, "the faces of the two take turns: %d", turns);
    /* one shape alone: what fill_mesh_raw sends */
    int16_t kept[6][6];
    uint8_t kept_col[6];
    set_light(-1, 3, -2, 32, 16);
    pose_at(f_pose, 100, -100, 300, 128, 256, -1);
    n = fill(pts, 8, faces, fl, near_c, 6, cull, cl, 20);
    CHECK(n == 6, "alone");
    memcpy(kept, tri, sizeof(kept));
    memcpy(kept_col, tri_col, sizeof(kept_col));
    reset();
    n = fmrb_gfx3d_fill_shapes(0, f_cam, CAM_BYTES, s, 1, f_light, 0, refs, 6);
    CHECK(n == 6 && !memcmp(kept, tri, sizeof(kept)) && !memcmp(kept_col, tri_col, sizeof(kept_col)), "as fill_mesh");
    /* as deep: in the order given; one color: one a command */
    s[0].pose[FMRB_G3D_POSE_YAW] = 100;
    memcpy(s[1].pose, s[0].pose, sizeof(s[0].pose));
    s[0].pose[FMRB_G3D_POSE_COLOR] = 0x1C;
    s[1].pose[FMRB_G3D_POSE_COLOR] = 0xE0;
    set_light(0, 0, 0, 64, 8);
    reset();
    n = fmrb_gfx3d_fill_shapes(0, f_cam, CAM_BYTES, s, 2, f_light, 20, refs, 12);
    for (int i = 0; i < n; i++) CHECK(tri_col[i] == (i % 4 < 2 ? 0x1C : 0xE0), "as deep: %d %02x", i, tri_col[i]);
    s[1].pose[FMRB_G3D_POSE_COLOR] = 0x1C;
    reset();
    fmrb_gfx3d_fill_shapes(0, f_cam, CAM_BYTES, s, 2, f_light, 20, refs, 12);
    CHECK(tris_out == 12 && last_colors_len == 1, "one color");
    /* one off the view is left out; none at all */
    s[0].pose[FMRB_G3D_POSE_X] = 5000;
    reset();
    CHECK(fmrb_gfx3d_fill_shapes(0, f_cam, CAM_BYTES, s, 2, f_light, 20, refs, 12) == 6, "one off");
    CHECK(fmrb_gfx3d_fill_shapes(0, f_cam, CAM_BYTES, s, 0, f_light, 20, refs, 0) == 0, "none");
    /* bad data: nothing is drawn */
    reset();
    CHECK(fmrb_gfx3d_fill_shapes(0, f_cam, CAM_BYTES, s, 2, f_light, 20, refs, 11) == FMRB_BOUNDARY_ERR_ARG, "short room");
    s[1].points_len = 84;
    CHECK(fmrb_gfx3d_fill_shapes(0, f_cam, CAM_BYTES, s, 2, f_light, 20, refs, 12) == FMRB_BOUNDARY_ERR_ARG, "a point past");
    s[1].points_len = 96;
    s[1].cull_len = 10;
    CHECK(fmrb_gfx3d_fill_shapes(0, f_cam, CAM_BYTES, s, 2, f_light, 20, refs, 12) == FMRB_BOUNDARY_ERR_ARG, "short cull");
    CHECK(fmrb_gfx3d_fill_shapes(0, f_cam, CAM_BYTES, s, FMRB_G3D_SHAPES_MAX + 1, f_light, 20, refs, 12) == FMRB_BOUNDARY_ERR_ARG,
          "too many");
    CHECK(calls == 0, "nothing drawn");
}

int main(void)
{
    test_sin();
    test_project();
    test_lines();
    test_mesh();
    test_lines3d();
    test_fog();
    test_faces();
    test_sphere();
    test_fill_cube();
    test_light();
    test_fill_cut();
    test_fill_round();
    test_fill_shapes();
    if (fails) {
        printf("gfx3d: %d FAILED\n", fails);
        return 1;
    }
    printf("gfx3d: ok\n");
    return 0;
}
