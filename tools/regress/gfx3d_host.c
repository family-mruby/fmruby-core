/*
 * The draw records' 3D (tools/regress/gfx3d_host.rb): the firmware's
 * draw_mesh_raw / draw_lines3d_raw / fill_mesh_raw / project3d_raw (main/app/fmrb_boundary_gfx3d.c
 * over components/fmrb_gfx/fmrb_gfx3d.c) built into a host library, with the
 * drawer's area, draw_lines_raw and fill_triangles_raw stood in here: the 2D
 * lines and triangles they send are kept for the record to read.
 */
#include <stdint.h>
#include "fmrb_gen/fmrb_boundary.h"

#define KEEP_MAX 8192

static int32_t area_w, area_h, lines_max;
static int32_t kept;
static int16_t kept_xy[KEEP_MAX * 6];
static uint8_t kept_color[KEEP_MAX];

void g3d_host_set(int32_t w, int32_t h, int32_t max)
{
    area_w = w;
    area_h = h;
    lines_max = max;
    kept = 0;
}

int32_t g3d_host_kept(void) { return kept; }
int32_t g3d_host_xy(int32_t i) { return kept_xy[i]; }
int32_t g3d_host_color(int32_t i) { return kept_color[i]; }

int32_t fmrb_bnd_gfx_draw_lines_max(void) { return lines_max; }
int32_t fmrb_bnd_gfx_area_width(int32_t gfx) { (void)gfx; return area_w; }
int32_t fmrb_bnd_gfx_area_height(int32_t gfx) { (void)gfx; return area_h; }

int32_t fmrb_bnd_gfx_draw_lines_raw(int32_t gfx, const uint8_t *coords, int32_t coords_len,
                                    const uint8_t *colors, int32_t colors_len)
{
    (void)gfx;
    const int32_t n = coords_len / 8;
    for (int32_t i = 0; i < n && kept < KEEP_MAX; i++, kept++) {
        for (int j = 0; j < 4; j++) {
            kept_xy[4 * kept + j] = (int16_t)(uint16_t)(coords[8 * i + 2 * j] | (coords[8 * i + 2 * j + 1] << 8));
        }
        kept_color[kept] = colors_len == 1 ? colors[0] : colors[i];
    }
    return n;
}

int32_t fmrb_bnd_gfx_fill_triangles_raw(int32_t gfx, const uint8_t *coords, int32_t coords_len,
                                        const uint8_t *colors, int32_t colors_len)
{
    (void)gfx;
    const int32_t n = coords_len / 12;
    for (int32_t i = 0; i < n && kept < KEEP_MAX; i++, kept++) {
        for (int j = 0; j < 6; j++) {
            kept_xy[6 * kept + j] = (int16_t)(uint16_t)(coords[12 * i + 2 * j] | (coords[12 * i + 2 * j + 1] << 8));
        }
        kept_color[kept] = colors_len == 1 ? colors[0] : colors[i];
    }
    return n;
}
