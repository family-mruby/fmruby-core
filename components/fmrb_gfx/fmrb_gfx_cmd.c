#include "fmrb_gfx_cmd.h"

#include <string.h>

#include "fmrb_app.h"
#include "fmrb_log.h"
#include "fmrb_msg.h"
#include "fmrb_present_pace.h"

static const char *TAG = "gfx_cmd";

// Host queue flow control. Owned by the host task, registered below.
static fmrb_semaphore_t g_flow_semaphore = NULL;

void fmrb_gfx_set_flow_semaphore(fmrb_semaphore_t sem)
{
    g_flow_semaphore = sem;
}

// Queue one command. The caller has already settled the flow-control
// accounting; this only moves the bytes.
static fmrb_err_t submit_queued(const fmrb_app_task_context_t *ctx, const gfx_cmd_t *cmd,
                                fmrb_semaphore_t sem)
{
    fmrb_msg_t msg = {
        .type = FMRB_MSG_TYPE_APP_GFX,
        .src_pid = ctx ? ctx->app_id : PROC_ID_KERNEL,
        .size = sizeof(gfx_cmd_t)
    };
    memcpy(msg.data, cmd, sizeof(gfx_cmd_t));

    fmrb_err_t ret = fmrb_msg_send(PROC_ID_HOST, &msg, 5000);
    if (ret != FMRB_OK) {
        FMRB_LOGE(TAG, "Failed to send graphics command: %d", ret);
        if (sem) {
            fmrb_semaphore_give(sem);  // give back the slot we never used
        }
    }
    // On success the host task releases the semaphore once it has the command.
    return ret;
}

/**
 * Queue a command without taking a flow-control slot.
 *
 * For callers that must not block on the flow semaphore because they are not
 * the app: the kernel's reap and the forced-kill path both release a dying
 * app's canvases, and neither may wait on a semaphore whose refill is paced by
 * app drawing. The command is marked so the host task does not give a slot
 * back for it, which is what keeps take and give balanced.
 */
fmrb_err_t fmrb_gfx_submit_unmetered(const gfx_cmd_t *cmd)
{
    if (!cmd) {
        return FMRB_ERR_INVALID_PARAM;
    }
    gfx_cmd_t copy = *cmd;
    copy.unmetered = 1;
    return submit_queued(fmrb_current(), &copy, NULL);
}

fmrb_err_t fmrb_gfx_submit(const gfx_cmd_t *cmd)
{
    return fmrb_gfx_submit_from(fmrb_current(), cmd);
}

fmrb_err_t fmrb_gfx_submit_from(const struct fmrb_app_task_context_s *ctx, const gfx_cmd_t *cmd)
{
    if (!cmd) {
        return FMRB_ERR_INVALID_PARAM;
    }

    if (!ctx) {
        FMRB_LOGE(TAG, "No app context for graphics command");
        return FMRB_ERR_INVALID_STATE;
    }

    // Reserving a slot keeps FMRB_HOST_HID_RESERVED_SLOTS free for input.
    fmrb_semaphore_t sem = g_flow_semaphore;
    if (sem) {
        // Wait as long as it takes: the queue draining is the only thing that
        // can make room, and dropping the command instead would lose drawing.
        if (fmrb_semaphore_take(sem, UINT32_MAX) != FMRB_PASS) {
            FMRB_LOGE(TAG, "Failed to acquire the graphics queue semaphore");
            return FMRB_ERR_TIMEOUT;
        }
    }

    return submit_queued(ctx, cmd, sem);
}

fmrb_err_t fmrb_gfx_submit_present(const struct fmrb_app_task_context_s *ctx, const gfx_cmd_t *cmd)
{
    // The desktop brings the input to the apps: it does not sleep on drawing.
    bool paced = cmd && ctx && ctx->type == APP_TYPE_USER_APP;
    if (paced) {
        fmrb_present_pace_begin(cmd->canvas_id);
    }
    fmrb_err_t ret = fmrb_gfx_submit_from(ctx, cmd);
    if (ret != FMRB_OK && paced) {
        fmrb_present_pace_cancel(cmd->canvas_id);
    }
    return ret;
}

fmrb_err_t fmrb_gfx_submit_sync(const struct fmrb_app_task_context_s *ctx, gfx_cmd_t *cmd,
                                const void *data, size_t data_len,
                                void *response, size_t *response_len, uint32_t timeout_ms)
{
    if (!cmd || !response || !response_len || *response_len > GFX_SYNC_RESPONSE_MAX) {
        return FMRB_ERR_INVALID_PARAM;
    }
    gfx_cmd_sync_ctx_t *sc = (gfx_cmd_sync_ctx_t *)fmrb_reply_new(sizeof(*sc) + data_len);
    if (!sc) {
        return FMRB_ERR_NO_MEMORY;
    }
    sc->result = -1;
    if (data_len > 0) {
        memcpy(sc->data, data, data_len);
    }
    cmd->sync = sc;
    // Metered like any other app command: it belongs inside the app's share
    // of the host queue.
    fmrb_err_t ret = fmrb_gfx_submit_from(ctx, cmd);
    cmd->sync = NULL;
    if (ret != FMRB_OK) {
        fmrb_reply_discard(sc);
        return ret;
    }
    if (!fmrb_reply_wait(sc, timeout_ms)) {
        FMRB_LOGW(TAG, "No answer to graphics command %d within %u ms", (int)cmd->cmd_type,
                  (unsigned)timeout_ms);
        return FMRB_ERR_TIMEOUT;
    }
    ret = (sc->result == 0) ? FMRB_OK : FMRB_ERR_FAILED;
    size_t n = sc->response_len < *response_len ? sc->response_len : *response_len;
    memcpy(response, sc->response, n);
    *response_len = n;
    fmrb_reply_discard(sc);
    return ret;
}

/* ---- command constructors ---------------------------------------------- */

// Every constructor starts here, so no field of the outgoing command is left
// holding whatever was on the caller's stack - the sync pointer above all.
static void cmd_begin(gfx_cmd_t *cmd, gfx_cmd_type_t type,
                      fmrb_canvas_handle_t canvas_id)
{
    memset(cmd, 0, sizeof(*cmd));
    cmd->cmd_type = type;
    cmd->canvas_id = canvas_id;
}

/* A queued gfx command is carried whole in an fmrb_msg_t payload. Keep the
   text buffer inside that budget: the failure mode otherwise is a silent
   overflow of the message data array at every draw_text. */
_Static_assert(sizeof(gfx_cmd_t) <= FMRB_MAX_MSG_PAYLOAD_SIZE,
               "gfx_cmd_t must fit in an fmrb_msg_t payload "
               "(lower FMRB_GFX_MAX_TEXT_LEN or raise FMRB_MAX_MSG_PAYLOAD_SIZE)");
/* The lines are sized to the text command's room, as the pixel chunk is. */
_Static_assert(sizeof(((gfx_cmd_t *)0)->params.lines) <=
                   sizeof(((gfx_cmd_t *)0)->params.text),
               "a LINES command must not grow gfx_cmd_t "
               "(lower FMRB_GFX_LINES_MAX or FMRB_GFX_LINES_EACH_MAX)");
_Static_assert(sizeof(((gfx_cmd_t *)0)->params.triangles) <=
                   sizeof(((gfx_cmd_t *)0)->params.text),
               "a TRIANGLES command must not grow gfx_cmd_t "
               "(lower FMRB_GFX_TRIANGLES_MAX or FMRB_GFX_TRIANGLES_EACH_MAX)");
/* The pixel chunk is sized to sit inside the union the text command already
   sets, so carrying pixels costs no queue memory. */
_Static_assert(sizeof(((gfx_cmd_t *)0)->params.sprite_image_data) <=
                   sizeof(((gfx_cmd_t *)0)->params.text),
               "a SPRITE_IMAGE_DATA chunk must not grow gfx_cmd_t "
               "(lower FMRB_GFX_SPRITE_DATA_CHUNK)");

// Copy src_len bytes into a fixed command buffer, truncating to fit.
//
// A truncation lands on a UTF-8 character boundary: cutting mid-sequence used
// to hand the renderer a partial character, which draws as garbage at the end
// of the line. Walking back over continuation bytes (0b10xxxxxx) reaches the
// start of the cut character; dropping it is the honest outcome when the buffer
// is full.
static void cmd_copy_bytes(char *dst, size_t dst_size, const char *src,
                           size_t src_len)
{
    if (dst_size == 0) {
        return;
    }
    size_t cap = dst_size - 1;
    size_t len = (!src) ? 0 : (src_len < cap ? src_len : cap);
    if (len && len < src_len) {
        while (len > 0 && ((unsigned char)src[len] & 0xC0) == 0x80) {
            len--;
        }
    }
    if (len) {
        memcpy(dst, src, len);
    }
    dst[len] = '\0';
}

void fmrb_gfx_cmd_clear(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                        fmrb_color_t color)
{
    cmd_begin(cmd, GFX_CMD_CLEAR, canvas_id);
    cmd->params.clear.color = color;
}

void fmrb_gfx_cmd_pixel(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                        int16_t x, int16_t y, fmrb_color_t color)
{
    cmd_begin(cmd, GFX_CMD_PIXEL, canvas_id);
    cmd->params.pixel.x = x;
    cmd->params.pixel.y = y;
    cmd->params.pixel.color = color;
}

void fmrb_gfx_cmd_get_pixel(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                            int16_t x, int16_t y)
{
    cmd_begin(cmd, GFX_CMD_GET_PIXEL, canvas_id);
    cmd->params.get_pixel.x = x;
    cmd->params.get_pixel.y = y;
}

void fmrb_gfx_cmd_line(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                       int16_t x1, int16_t y1, int16_t x2, int16_t y2,
                       fmrb_color_t color)
{
    cmd_begin(cmd, GFX_CMD_LINE, canvas_id);
    cmd->params.line.x1 = x1;
    cmd->params.line.y1 = y1;
    cmd->params.line.x2 = x2;
    cmd->params.line.y2 = y2;
    cmd->params.line.color = color;
}

void fmrb_gfx_cmd_lines(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                        fmrb_color_t color, bool per_line)
{
    cmd_begin(cmd, GFX_CMD_LINES, canvas_id);
    cmd->params.lines.per_line = per_line ? 1 : 0;
    cmd->params.lines.color = color;
}

bool fmrb_gfx_cmd_lines_add(gfx_cmd_t *cmd, int16_t x0, int16_t y0,
                            int16_t x1, int16_t y1, fmrb_color_t color)
{
    uint8_t n = cmd->params.lines.count;
    int16_t *xy;
    if (cmd->params.lines.per_line) {
        if (n >= FMRB_GFX_LINES_EACH_MAX) {
            return false;
        }
        xy = &cmd->params.lines.u.each.xy[4 * n];
        cmd->params.lines.u.each.colors[n] = color;
    } else {
        if (n >= FMRB_GFX_LINES_MAX) {
            return false;
        }
        xy = &cmd->params.lines.u.xy[4 * n];
    }
    xy[0] = x0;
    xy[1] = y0;
    xy[2] = x1;
    xy[3] = y1;
    cmd->params.lines.count = (uint8_t)(n + 1);
    return true;
}

void fmrb_gfx_cmd_triangles(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                            fmrb_color_t color, bool per_tri)
{
    cmd_begin(cmd, GFX_CMD_TRIANGLES, canvas_id);
    cmd->params.triangles.per_tri = per_tri ? 1 : 0;
    cmd->params.triangles.color = color;
}

bool fmrb_gfx_cmd_triangles_add(gfx_cmd_t *cmd, const int16_t t[6], fmrb_color_t color)
{
    const uint8_t n = cmd->params.triangles.count;
    int16_t *xy;
    if (cmd->params.triangles.per_tri) {
        if (n >= FMRB_GFX_TRIANGLES_EACH_MAX) {
            return false;
        }
        xy = &cmd->params.triangles.u.each.xy[6 * n];
        cmd->params.triangles.u.each.colors[n] = color;
    } else {
        if (n >= FMRB_GFX_TRIANGLES_MAX) {
            return false;
        }
        xy = &cmd->params.triangles.u.xy[6 * n];
    }
    memcpy(xy, t, 6 * sizeof(int16_t));
    cmd->params.triangles.count = (uint8_t)(n + 1);
    return true;
}

void fmrb_gfx_cmd_rect(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                       int16_t x, int16_t y, uint16_t w, uint16_t h,
                       fmrb_color_t color, bool filled)
{
    cmd_begin(cmd, GFX_CMD_RECT, canvas_id);
    cmd->params.rect.rect.x = x;
    cmd->params.rect.rect.y = y;
    cmd->params.rect.rect.width = w;
    cmd->params.rect.rect.height = h;
    cmd->params.rect.color = color;
    cmd->params.rect.filled = filled;
}

void fmrb_gfx_cmd_blend_rect(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                             int16_t x, int16_t y, uint16_t w, uint16_t h,
                             fmrb_color_t color, uint8_t mode)
{
    cmd_begin(cmd, GFX_CMD_BLEND_RECT, canvas_id);
    cmd->params.blend_rect.rect.x = x;
    cmd->params.blend_rect.rect.y = y;
    cmd->params.blend_rect.rect.width = w;
    cmd->params.blend_rect.rect.height = h;
    cmd->params.blend_rect.color = color;
    cmd->params.blend_rect.mode = mode;
}

void fmrb_gfx_cmd_round_rect(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                             int16_t x, int16_t y, int16_t w, int16_t h,
                             int16_t radius, fmrb_color_t color, bool filled)
{
    cmd_begin(cmd, GFX_CMD_ROUND_RECT, canvas_id);
    cmd->params.round_rect.x = x;
    cmd->params.round_rect.y = y;
    cmd->params.round_rect.w = w;
    cmd->params.round_rect.h = h;
    cmd->params.round_rect.radius = radius;
    cmd->params.round_rect.color = color;
    cmd->params.round_rect.filled = filled;
}

void fmrb_gfx_cmd_circle(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                         int16_t x, int16_t y, int16_t radius,
                         fmrb_color_t color, bool filled)
{
    cmd_begin(cmd, GFX_CMD_CIRCLE, canvas_id);
    cmd->params.circle.x = x;
    cmd->params.circle.y = y;
    cmd->params.circle.radius = radius;
    cmd->params.circle.color = color;
    cmd->params.circle.filled = filled;
}

void fmrb_gfx_cmd_ellipse(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                          int16_t x, int16_t y, int16_t rx, int16_t ry,
                          fmrb_color_t color, bool filled)
{
    cmd_begin(cmd, GFX_CMD_ELLIPSE, canvas_id);
    cmd->params.ellipse.x = x;
    cmd->params.ellipse.y = y;
    cmd->params.ellipse.rx = rx;
    cmd->params.ellipse.ry = ry;
    cmd->params.ellipse.color = color;
    cmd->params.ellipse.filled = filled;
}

void fmrb_gfx_cmd_triangle(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                           int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                           int16_t x2, int16_t y2, fmrb_color_t color,
                           bool filled)
{
    cmd_begin(cmd, GFX_CMD_TRIANGLE, canvas_id);
    cmd->params.triangle.x0 = x0;
    cmd->params.triangle.y0 = y0;
    cmd->params.triangle.x1 = x1;
    cmd->params.triangle.y1 = y1;
    cmd->params.triangle.x2 = x2;
    cmd->params.triangle.y2 = y2;
    cmd->params.triangle.color = color;
    cmd->params.triangle.filled = filled;
}

void fmrb_gfx_cmd_arc(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                      int16_t x, int16_t y, int16_t r0, int16_t r1,
                      int16_t angle0, int16_t angle1, fmrb_color_t color,
                      bool filled)
{
    cmd_begin(cmd, GFX_CMD_ARC, canvas_id);
    cmd->params.arc.x = x;
    cmd->params.arc.y = y;
    cmd->params.arc.r0 = r0;
    cmd->params.arc.r1 = r1;
    cmd->params.arc.angle0 = angle0;
    cmd->params.arc.angle1 = angle1;
    cmd->params.arc.color = color;
    cmd->params.arc.filled = filled;
}

void fmrb_gfx_cmd_text_n(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                         int16_t x, int16_t y, const char *text,
                         size_t text_len, fmrb_color_t color,
                         fmrb_color_t bg_color, bool bg_transparent,
                         fmrb_font_size_t font_size, uint8_t hybrid_mode)
{
    cmd_begin(cmd, GFX_CMD_TEXT, canvas_id);
    cmd->params.text.x = x;
    cmd->params.text.y = y;
    cmd->params.text.color = color;
    cmd->params.text.bg_color = bg_color;
    cmd->params.text.bg_transparent = bg_transparent;
    cmd->params.text.font_size = font_size;
    cmd->params.text.hybrid_mode = hybrid_mode;
    cmd_copy_bytes(cmd->params.text.text, sizeof(cmd->params.text.text), text,
                   text_len);
}

void fmrb_gfx_cmd_text(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                       int16_t x, int16_t y, const char *text,
                       fmrb_color_t color, fmrb_color_t bg_color,
                       bool bg_transparent, fmrb_font_size_t font_size,
                       uint8_t hybrid_mode)
{
    fmrb_gfx_cmd_text_n(cmd, canvas_id, x, y, text, text ? strlen(text) : 0,
                        color, bg_color, bg_transparent, font_size,
                        hybrid_mode);
}

void fmrb_gfx_cmd_text_size(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                            uint8_t size)
{
    cmd_begin(cmd, GFX_CMD_TEXT_SIZE, canvas_id);
    cmd->params.text_size.size = size;
}

void fmrb_gfx_cmd_set_font(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                           uint8_t family, uint8_t size)
{
    cmd_begin(cmd, GFX_CMD_SET_FONT, canvas_id);
    cmd->params.set_font.family = family;
    cmd->params.set_font.size = size;
}

void fmrb_gfx_cmd_present(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                          int16_t x, int16_t y, fmrb_color_t transparent_color)
{
    cmd_begin(cmd, GFX_CMD_PRESENT, canvas_id);
    cmd->params.present.x = x;
    cmd->params.present.y = y;
    cmd->params.present.transparent_color = transparent_color;
}

void fmrb_gfx_cmd_draw_image(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                             uint16_t image_id, int16_t x, int16_t y,
                             uint8_t flags, int16_t scale_x_fp8,
                             int16_t scale_y_fp8)
{
    cmd_begin(cmd, GFX_CMD_DRAW_IMAGE, canvas_id);
    cmd->params.draw_image.image_id = image_id;
    cmd->params.draw_image.x = x;
    cmd->params.draw_image.y = y;
    cmd->params.draw_image.flags = flags;
    cmd->params.draw_image.scale_x_fp8 = scale_x_fp8;
    cmd->params.draw_image.scale_y_fp8 = scale_y_fp8;
}

void fmrb_gfx_cmd_draw_image_masked(gfx_cmd_t *cmd,
                                    fmrb_canvas_handle_t canvas_id,
                                    uint16_t image_id, uint16_t mask_id,
                                    int16_t x, int16_t y)
{
    cmd_begin(cmd, GFX_CMD_DRAW_IMAGE_MASKED, canvas_id);
    cmd->params.draw_image_masked.image_id = image_id;
    cmd->params.draw_image_masked.mask_id = mask_id;
    cmd->params.draw_image_masked.x = x;
    cmd->params.draw_image_masked.y = y;
}

void fmrb_gfx_cmd_draw_tile(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                            uint16_t image_id, int16_t src_x, int16_t src_y,
                            uint16_t w, uint16_t h, int16_t dst_x,
                            int16_t dst_y)
{
    cmd_begin(cmd, GFX_CMD_DRAW_TILE, canvas_id);
    cmd->params.draw_tile.image_id = image_id;
    cmd->params.draw_tile.src_x = src_x;
    cmd->params.draw_tile.src_y = src_y;
    cmd->params.draw_tile.w = w;
    cmd->params.draw_tile.h = h;
    cmd->params.draw_tile.dst_x = dst_x;
    cmd->params.draw_tile.dst_y = dst_y;
}

void fmrb_gfx_cmd_draw_tile_scaled(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                                   uint16_t image_id, int16_t src_x, int16_t src_y,
                                   uint16_t w, uint16_t h, int16_t dst_x,
                                   int16_t dst_y, int8_t scale, int16_t clip_x,
                                   int16_t clip_y, uint16_t clip_w, uint16_t clip_h)
{
    cmd_begin(cmd, GFX_CMD_DRAW_TILE_SCALED, canvas_id);
    cmd->params.draw_tile_scaled.image_id = image_id;
    cmd->params.draw_tile_scaled.src_x = src_x;
    cmd->params.draw_tile_scaled.src_y = src_y;
    cmd->params.draw_tile_scaled.w = w;
    cmd->params.draw_tile_scaled.h = h;
    cmd->params.draw_tile_scaled.dst_x = dst_x;
    cmd->params.draw_tile_scaled.dst_y = dst_y;
    cmd->params.draw_tile_scaled.scale = scale;
    cmd->params.draw_tile_scaled.clip_x = clip_x;
    cmd->params.draw_tile_scaled.clip_y = clip_y;
    cmd->params.draw_tile_scaled.clip_w = clip_w;
    cmd->params.draw_tile_scaled.clip_h = clip_h;
}

bool fmrb_gfx_cmd_sprite_image_data(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                                    uint16_t image_id, int16_t x, int16_t y,
                                    uint16_t w, uint16_t h, const uint8_t *pixels)
{
    size_t n = (size_t)w * h;
    if (n > FMRB_GFX_SPRITE_DATA_CHUNK) return false;
    cmd_begin(cmd, GFX_CMD_SPRITE_IMAGE_DATA, canvas_id);
    cmd->params.sprite_image_data.image_id = image_id;
    cmd->params.sprite_image_data.x = x;
    cmd->params.sprite_image_data.y = y;
    cmd->params.sprite_image_data.w = w;
    cmd->params.sprite_image_data.h = h;
    memcpy(cmd->params.sprite_image_data.pixels, pixels, n);
    return true;
}

void fmrb_gfx_cmd_delete_image(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                               uint16_t image_id)
{
    cmd_begin(cmd, GFX_CMD_DELETE_IMAGE, canvas_id);
    cmd->params.delete_image.image_id = image_id;
}

void fmrb_gfx_cmd_delete_mask(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                              uint16_t mask_id)
{
    cmd_begin(cmd, GFX_CMD_DELETE_MASK, canvas_id);
    cmd->params.delete_mask.mask_id = mask_id;
}

void fmrb_gfx_cmd_set_output_level(gfx_cmd_t *cmd,
                                   fmrb_canvas_handle_t canvas_id,
                                   uint8_t level)
{
    cmd_begin(cmd, GFX_CMD_SET_OUTPUT_LEVEL, canvas_id);
    cmd->params.set_output_level.level = level;
}

void fmrb_gfx_cmd_set_chroma_level(gfx_cmd_t *cmd,
                                   fmrb_canvas_handle_t canvas_id,
                                   uint8_t level)
{
    cmd_begin(cmd, GFX_CMD_SET_CHROMA_LEVEL, canvas_id);
    cmd->params.set_chroma_level.level = level;
}

void fmrb_gfx_cmd_load_sprite_image_bmp_n(gfx_cmd_t *cmd,
                                          fmrb_canvas_handle_t canvas_id,
                                          uint16_t image_id, const char *path,
                                          size_t path_len)
{
    cmd_begin(cmd, GFX_CMD_LOAD_SPRITE_IMAGE_BMP, canvas_id);
    cmd->params.load_sprite_image_bmp.image_id = image_id;
    cmd_copy_bytes(cmd->params.load_sprite_image_bmp.path,
                   sizeof(cmd->params.load_sprite_image_bmp.path), path,
                   path_len);
}

void fmrb_gfx_cmd_load_sprite_image_bmp(gfx_cmd_t *cmd,
                                        fmrb_canvas_handle_t canvas_id,
                                        uint16_t image_id, const char *path)
{
    fmrb_gfx_cmd_load_sprite_image_bmp_n(cmd, canvas_id, image_id, path,
                                         path ? strlen(path) : 0);
}

void fmrb_gfx_cmd_export_frame_n(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                                 const char *path, size_t path_len)
{
    cmd_begin(cmd, GFX_CMD_EXPORT_FRAME, canvas_id);
    cmd_copy_bytes(cmd->params.export_frame.path,
                   sizeof(cmd->params.export_frame.path), path, path_len);
}

void fmrb_gfx_cmd_export_frame(gfx_cmd_t *cmd, fmrb_canvas_handle_t canvas_id,
                               const char *path)
{
    fmrb_gfx_cmd_export_frame_n(cmd, canvas_id, path, path ? strlen(path) : 0);
}

void fmrb_gfx_cmd_delete_sprite_image(gfx_cmd_t *cmd,
                                      fmrb_canvas_handle_t canvas_id,
                                      uint16_t image_id)
{
    cmd_begin(cmd, GFX_CMD_DELETE_SPRITE_IMAGE, canvas_id);
    cmd->params.delete_sprite_image.image_id = image_id;
}

void fmrb_gfx_cmd_set_sprite_image_target(gfx_cmd_t *cmd,
                                          fmrb_canvas_handle_t canvas_id,
                                          uint16_t image_id)
{
    cmd_begin(cmd, GFX_CMD_SET_SPRITE_IMAGE_TARGET, canvas_id);
    cmd->params.set_sprite_image_target.image_id = image_id;
}

void fmrb_gfx_cmd_set_sprite_image_transparent(gfx_cmd_t *cmd,
                                               fmrb_canvas_handle_t canvas_id,
                                               uint16_t image_id,
                                               uint8_t transparent_color,
                                               bool use_transparent)
{
    cmd_begin(cmd, GFX_CMD_SET_SPRITE_IMAGE_TRANSPARENT, canvas_id);
    cmd->params.set_sprite_image_transparent.image_id = image_id;
    cmd->params.set_sprite_image_transparent.transparent_color = transparent_color;
    cmd->params.set_sprite_image_transparent.use_transparent = use_transparent ? 1 : 0;
}

void fmrb_gfx_cmd_delete_sprite_instance(gfx_cmd_t *cmd,
                                         fmrb_canvas_handle_t canvas_id,
                                         uint16_t instance_id)
{
    cmd_begin(cmd, GFX_CMD_DELETE_SPRITE_INSTANCE, canvas_id);
    cmd->params.delete_sprite_instance.instance_id = instance_id;
}

void fmrb_gfx_cmd_sprite_instance_move(gfx_cmd_t *cmd,
                                       fmrb_canvas_handle_t canvas_id,
                                       uint16_t instance_id, int16_t x,
                                       int16_t y)
{
    cmd_begin(cmd, GFX_CMD_SPRITE_INSTANCE_MOVE, canvas_id);
    cmd->params.sprite_instance_move.instance_id = instance_id;
    cmd->params.sprite_instance_move.x = x;
    cmd->params.sprite_instance_move.y = y;
}

void fmrb_gfx_cmd_sprite_instance_set_visible(gfx_cmd_t *cmd,
                                              fmrb_canvas_handle_t canvas_id,
                                              uint16_t instance_id,
                                              bool visible)
{
    cmd_begin(cmd, GFX_CMD_SPRITE_INSTANCE_SET_VISIBLE, canvas_id);
    cmd->params.sprite_instance_set_visible.instance_id = instance_id;
    cmd->params.sprite_instance_set_visible.visible = visible ? 1 : 0;
}

void fmrb_gfx_cmd_sprite_instance_set_frame(gfx_cmd_t *cmd,
                                            fmrb_canvas_handle_t canvas_id,
                                            uint16_t instance_id,
                                            uint8_t frame_index)
{
    cmd_begin(cmd, GFX_CMD_SPRITE_INSTANCE_SET_FRAME, canvas_id);
    cmd->params.sprite_instance_set_frame.instance_id = instance_id;
    cmd->params.sprite_instance_set_frame.frame_index = frame_index;
}

void fmrb_gfx_cmd_set_sprite_source(gfx_cmd_t *cmd,
                                    fmrb_canvas_handle_t canvas_id,
                                    uint16_t instance_id,
                                    int16_t x, int16_t y,
                                    uint16_t w, uint16_t h)
{
    cmd_begin(cmd, GFX_CMD_SET_SPRITE_SOURCE, canvas_id);
    cmd->params.set_sprite_source.instance_id = instance_id;
    cmd->params.set_sprite_source.x = x;
    cmd->params.set_sprite_source.y = y;
    cmd->params.set_sprite_source.w = w;
    cmd->params.set_sprite_source.h = h;
}

void fmrb_gfx_cmd_set_sprite_z(gfx_cmd_t *cmd,
                               fmrb_canvas_handle_t canvas_id,
                               uint16_t instance_id, int16_t z)
{
    cmd_begin(cmd, GFX_CMD_SET_SPRITE_Z, canvas_id);
    cmd->params.set_sprite_z.instance_id = instance_id;
    cmd->params.set_sprite_z.z = z;
}

void fmrb_gfx_cmd_set_canvas_visible(gfx_cmd_t *cmd,
                                     fmrb_canvas_handle_t canvas_id,
                                     bool visible)
{
    cmd_begin(cmd, GFX_CMD_SET_CANVAS_VISIBLE, canvas_id);
    cmd->params.set_canvas_visible.visible = visible ? 1 : 0;
}

void fmrb_gfx_cmd_delete_all_sprites(gfx_cmd_t *cmd,
                                     fmrb_canvas_handle_t canvas_id)
{
    cmd_begin(cmd, GFX_CMD_DELETE_ALL_SPRITES, canvas_id);
}
