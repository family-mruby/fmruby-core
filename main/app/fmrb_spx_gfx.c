/**
 * @file fmrb_spx_gfx.c
 * @brief Implementation of the Spinel FmrbGfx FFI shim (fmrb_spx_gfx.h): the
 *        drawer, which the app boundary (fmrb_boundary_gfx.c) does not carry,
 *        and the generated adaptors of its record and byte results.
 *
 * The receiver arrives as a plain int: the number of the FmrbGfx object's
 * drawer (fmrb_gfx_drawer.h), which has the canvas and the drawing origin, as
 * for the boundary's functions (doc/app_boundary W4b).
 */
#include "fmrb_spx_gfx.h"

#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "fmrb_app.h"
#include "fmrb_gfx.h"
#include "fmrb_gfx_cmd.h"
#include "fmrb_gfx_msg.h"
#include "fmrb_err.h"
#include "fmrb_msg.h"
#include "fmrb_mem.h"
#include "fmrb_rtos.h"
#include "fmrb_hal.h"
#include "fmrb_task_config.h"
#include "fmrb_link_protocol.h"
#include "fmrb_transport.h"
#include "fmrb_file_transfer_msg.h"
#include "fmrb_kernel.h"
#include "fmrb_hal_time.h"
#include "fmrb_attr.h"
#include "fmrb_gfx_drawer.h"
#include "fmrb_gfx3d.h"
#include "fmrb_gen/fmrb_boundary.h"
#ifndef CONFIG_IDF_TARGET_LINUX
#include "esp_heap_caps.h"
#endif

/* The current instance's :binstr length (runtime sp_ctx.c; the host C
   cannot include sp_ctx.h, so it is declared here). */
int *sp_ctx_ffi_bin_len(void);

/* ---- the drawer (FmrbGfx.new, _set_origin, destroy) ---------------------- */

int fmrb_spx_gfx_drawer_open(int canvas_id, int width, int height)
{
    return (int)fmrb_gfx_drawer_open(canvas_id, width, height);
}

int fmrb_spx_gfx_drawer_set_origin(int drawer, int x, int y, int w, int h)
{
    return (int)fmrb_gfx_drawer_set_origin(drawer, x, y, w, h);
}

int fmrb_spx_gfx_destroy(int drawer)
{
    fmrb_gfx_drawer_destroy(drawer);
    return 0;
}

/* ---- FmrbGfx::Mesh's cull data (fmrb_gfx3d.h, doc/line_batch_3d L4) ------ */

/* The bounding sphere of packed points: center x, y, z and radius. */
const char *fmrb_spx_g3d_bound(const char *points, int len)
{
    FMRB_EXT_RAM_BSS_ATTR static uint8_t buf[16];
    int32_t s[4];
    fmrb_g3d_bound((const uint8_t *)points, len > 0 ? len / 12 : 0, s);
    for (int i = 0; i < 16; i++) buf[i] = (uint8_t)((uint32_t)s[i / 4] >> (8 * (i % 4)));
    *sp_ctx_ffi_bin_len() = (int)sizeof(buf);
    return (const char *)buf;
}

/* A face's plane (FMRB_G3D_FACE_INTS int32) from its packed point numbers. */
const char *fmrb_spx_g3d_face(const char *points, int len, const char *idx, int idx_len)
{
    FMRB_EXT_RAM_BSS_ATTR static uint8_t buf[4 * FMRB_G3D_FACE_INTS];
    int32_t pl[FMRB_G3D_FACE_INTS];
    fmrb_g3d_face_plane((const uint8_t *)points, len > 0 ? len / 12 : 0, (const uint8_t *)idx,
                        idx_len > 0 ? idx_len / 2 : 0, pl);
    for (int i = 0; i < (int)sizeof(buf); i++) buf[i] = (uint8_t)((uint32_t)pl[i / 4] >> (8 * (i % 4)));
    *sp_ctx_ffi_bin_len() = (int)sizeof(buf);
    return (const char *)buf;
}

/* Camera3D#depth: how deep a point is before the packed camera (negative
   behind it, so not a boundary function). */
int fmrb_spx_g3d_depth(const char *cam, int len, int x, int y, int z)
{
    int32_t c[FMRB_G3D_CAM_INTS];
    if (len != (int)sizeof(c)) return 0;
    const uint8_t *p = (const uint8_t *)cam;
    for (int i = 0; i < FMRB_G3D_CAM_INTS; i++, p += 4) {
        c[i] = (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
    }
    return (int)fmrb_g3d_depth(c, x, y, z);
}

/* FmrbGfx#fill_meshes: list is the shapes one after the other, each its pose
   (8 int32), the lengths of its points, faces, colors and cull data (4 int32),
   then those bytes. room is what they are worked out in; with too little the
   answer is -(the bytes needed) - 16, and nothing is drawn. */
int fmrb_spx_g3d_fill_shapes(int gfx, const char *cam, int cam_len, const char *list, int list_len, int n,
                             const char *light, int light_len, const char *room, int room_len)
{
    enum { HEAD = 4 * (FMRB_G3D_POSE_INTS + 4), ALIGN = _Alignof(fmrb_g3d_shape_t) };
    if (n < 0 || n > FMRB_G3D_SHAPES_MAX) return FMRB_BOUNDARY_ERR_ARG;
    fmrb_g3d_shape_t *shapes = (fmrb_g3d_shape_t *)(((uintptr_t)room + ALIGN - 1) / ALIGN * ALIGN);
    int32_t need = ALIGN + n * (int32_t)sizeof(fmrb_g3d_shape_t);
    const bool fits = room_len >= need;
    const uint8_t *p = (const uint8_t *)list;
    int32_t left = list_len, faces = 0;
    for (int i = 0; i < n; i++) {
        int32_t v[FMRB_G3D_POSE_INTS + 4];
        if (left < HEAD) return FMRB_BOUNDARY_ERR_ARG;
        for (int j = 0; j < FMRB_G3D_POSE_INTS + 4; j++, p += 4) {
            v[j] = (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
        }
        left -= HEAD;
        const uint8_t *at[4];
        for (int j = 0; j < 4; j++) {
            const int32_t len = v[FMRB_G3D_POSE_INTS + j];
            if (len < 0 || len > left) return FMRB_BOUNDARY_ERR_ARG;
            at[j] = p;
            p += len;
            left -= len;
        }
        const int32_t *len = v + FMRB_G3D_POSE_INTS;
        const int32_t nf = fmrb_g3d_cull_faces(at[3], len[3]);
        if (nf < 0 || nf > INT16_MAX) return FMRB_BOUNDARY_ERR_ARG;
        faces += nf;
        if (!fits) continue;
        shapes[i] = (fmrb_g3d_shape_t){
            .points = at[0], .faces = at[1], .fcolors = at[2], .cull = at[3],
            .points_len = len[0], .faces_len = len[1], .fcolors_len = len[2], .cull_len = len[3],
        };
        memcpy(shapes[i].pose, v, sizeof(shapes[i].pose));
    }
    need += faces * (int32_t)sizeof(fmrb_g3d_face_ref_t);
    if (room_len < need) return -need - 16;
    return (int)fmrb_gfx3d_fill_shapes(gfx, (const uint8_t *)cam, cam_len, shapes, n, (const uint8_t *)light, light_len,
                                       (fmrb_g3d_face_ref_t *)(shapes + n), faces);
}

/* The adaptors of the boundary functions that give back a record or bytes
   (generated from sig/, doc/app_boundary): Spinel takes those as :binstr. */
#include "fmrb_gen/fmrb_boundary_spx.inc"
