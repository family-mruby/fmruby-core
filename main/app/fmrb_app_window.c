// App windows: the window list, z-order, position and size, fullscreen and
// screen modes, the hit shapes of frameless windows, and who hid the pointer.

#include "fmrb_app_internal.h"
#include "host_task.h"

static const char *TAG = "fmrb_app";

// Bumped whenever a window's place changes (fmrb_app_window_list_gen). In
// PSRAM with the pool it describes: internal RAM does not grow for it.
FMRB_EXT_RAM_BSS_ATTR static volatile uint32_t g_window_gen;

// The hit shapes of frameless windows, one per slot (fmrb_app_set_hit_shape,
// doc/frameless_window/ W3b). PSRAM, under g_ctx_lock; a slot's is withdrawn
// when the slot is handed out again.
FMRB_EXT_RAM_BSS_ATTR static uint8_t g_hit_shape[FMRB_MAX_APPS][FMRB_HIT_SHAPE_MAX];
FMRB_EXT_RAM_BSS_ATTR uint16_t g_hit_shape_len[FMRB_MAX_APPS];

/**
 * Get window information list for all active apps
 * Returns array of window info (pid, x, y, width, height) for RUNNING/SUSPENDED apps
 */
int32_t fmrb_app_get_window_list(fmrb_window_info_t* list, int32_t max_count) {
    if (!list || max_count <= 0) return 0;

    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);

    int32_t count = 0;
    for (int32_t i = 0; i < FMRB_MAX_APPS && count < max_count; i++) {
        fmrb_app_task_context_t* ctx = &g_ctx_pool[i];

        // Only include RUNNING or SUSPENDED apps with visible windows
        if ((ctx->state == PROC_STATE_RUNNING || ctx->state == PROC_STATE_SUSPENDED) &&
            !ctx->headless && ctx->window_width > 0 && ctx->window_height > 0) {

            list[count].pid = (uint8_t)ctx->app_id;
            strncpy(list[count].app_name, ctx->app_name, FMRB_MAX_APP_NAME - 1);
            list[count].app_name[FMRB_MAX_APP_NAME - 1] = '\0';
            list[count].x = ctx->window_pos_x;
            list[count].y = ctx->window_pos_y;
            list[count].width = ctx->window_width;
            list[count].height = ctx->window_height;
            list[count].z_order = ctx->z_order;
            list[count].fullscreen = ctx->fullscreen;
            list[count].resizable = ctx->resizable;
            list[count].min_width = ctx->min_window_width;
            list[count].min_height = ctx->min_window_height;
            list[count].frameless = ctx->frameless;
            list[count].drag = ctx->window_drag;

            count++;
        }
    }

    fmrb_semaphore_give(g_ctx_lock);
    return count;
}
// Z-order threshold for reordering (leave some headroom before uint8_t max)
#define FMRB_Z_ORDER_REORDER_THRESHOLD 20

/**
 * Reorder all z_order values to compact them
 * system_desktop stays at Z=0, system_overlay stays at Z=254, others are reassigned sequentially
 */
static void reorder_z_orders(void) {
    // Collect user app windows (excluding desktop, overlay, and headless)
    fmrb_app_task_context_t* windows[FMRB_MAX_APPS];
    int32_t count = 0;

    for (int32_t i = 0; i < FMRB_MAX_APPS; i++) {
        fmrb_app_task_context_t* ctx = &g_ctx_pool[i];
        if ((ctx->state == PROC_STATE_RUNNING || ctx->state == PROC_STATE_SUSPENDED) &&
            !ctx->headless &&
            strcmp(ctx->app_name, "system_desktop") != 0 &&
            strcmp(ctx->app_name, "system_overlay") != 0) {
            windows[count++] = ctx;
        }
    }

    // Sort by current z_order (bubble sort - simple for small arrays)
    for (int32_t i = 0; i < count - 1; i++) {
        for (int32_t j = 0; j < count - i - 1; j++) {
            if (windows[j]->z_order > windows[j + 1]->z_order) {
                fmrb_app_task_context_t* temp = windows[j];
                windows[j] = windows[j + 1];
                windows[j + 1] = temp;
            }
        }
    }

    // Reassign z_order sequentially starting from 1
    // (system_gui stays at 0)
    for (int32_t i = 0; i < count; i++) {
        uint8_t old_z = windows[i]->z_order;
        windows[i]->z_order = i + 1;

        if (old_z != windows[i]->z_order) {
            FMRB_LOGI(TAG, "Reordered '%s' (PID %d): Z %d -> %d",
                      windows[i]->app_name, windows[i]->app_id, old_z, windows[i]->z_order);

            // Send updated z_order to Host
            fmrb_link_graphics_set_window_order_t cmd = {
                .canvas_id = windows[i]->canvas_id,
                .z_order = (int16_t)windows[i]->z_order
            };

            fmrb_transport_send(
                FMRB_LINK_TYPE_GRAPHICS,
                FMRB_LINK_GFX_SET_WINDOW_ORDER,
                (const uint8_t*)&cmd,
                sizeof(cmd),
                FMRB_TRANSPORT_TIMEOUT_DEFAULT
            );
        }
    }

    FMRB_LOGI(TAG, "Z-order reordering complete (%d windows)", count);
}

/**
 * Bring window to front by updating z_order
 * System/gui_app (z=0) cannot be brought to front
 * Automatically reorders when z_order exceeds threshold
 */
fmrb_err_t fmrb_app_bring_to_front(uint8_t pid) {
    if (pid >= FMRB_MAX_APPS) {
        return FMRB_ERR_INVALID_PARAM;
    }

    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);

    fmrb_app_task_context_t* target_ctx = &g_ctx_pool[pid];

    // Check if target app exists and has a window
    if (target_ctx->state != PROC_STATE_RUNNING && target_ctx->state != PROC_STATE_SUSPENDED) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_STATE;
    }

    if (target_ctx->headless) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_PARAM;
    }

    // system_desktop has fixed z-order (z=0 bg + z=254 fg)
    if (strcmp(target_ctx->app_name, "system_desktop") == 0) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_OK;
    }

    // Find current max z_order (excluding desktop and overlay)
    uint8_t max_z = 0;
    for (int32_t i = 0; i < FMRB_MAX_APPS; i++) {
        fmrb_app_task_context_t* ctx = &g_ctx_pool[i];
        if ((ctx->state == PROC_STATE_RUNNING || ctx->state == PROC_STATE_SUSPENDED) &&
            !ctx->headless &&
            strcmp(ctx->app_name, "system_desktop") != 0 &&
            ctx->z_order > max_z) {
            max_z = ctx->z_order;
        }
    }

    // If already at front, do nothing
    if (target_ctx->z_order == max_z) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_OK;
    }

    // Check if we need to reorder due to threshold
    if (max_z >= FMRB_Z_ORDER_REORDER_THRESHOLD) {
        FMRB_LOGI(TAG, "Z-order reached threshold (%d >= %d), reordering...",
                  max_z, FMRB_Z_ORDER_REORDER_THRESHOLD);
        reorder_z_orders();

        // After reordering, find new max_z
        max_z = 0;
        for (int32_t i = 0; i < FMRB_MAX_APPS; i++) {
            fmrb_app_task_context_t* ctx = &g_ctx_pool[i];
            if ((ctx->state == PROC_STATE_RUNNING || ctx->state == PROC_STATE_SUSPENDED) &&
                !ctx->headless &&
                strcmp(ctx->app_name, "system_desktop") != 0 &&
                strcmp(ctx->app_name, "system_overlay") != 0 &&
                ctx->z_order > max_z) {
                max_z = ctx->z_order;
            }
        }
    }

    // Set target to front
    uint8_t old_z = target_ctx->z_order;
    target_ctx->z_order = max_z + 1;

    FMRB_LOGI(TAG, "Brought '%s' (PID %d) to front: Z %d -> %d",
              target_ctx->app_name, pid, old_z, target_ctx->z_order);

    // Send SET_WINDOW_ORDER command to Host
    fmrb_link_graphics_set_window_order_t cmd = {
        .canvas_id = target_ctx->canvas_id,
        .z_order = (int16_t)target_ctx->z_order
    };

    fmrb_err_t ret = fmrb_transport_send(
        FMRB_LINK_TYPE_GRAPHICS,
        FMRB_LINK_GFX_SET_WINDOW_ORDER,
        (const uint8_t*)&cmd,
        sizeof(cmd),
        FMRB_TRANSPORT_TIMEOUT_DEFAULT
    );

    if (ret != FMRB_OK) {
        FMRB_LOGW(TAG, "Failed to send SET_WINDOW_ORDER to Host: %d", ret);
    }

    fmrb_semaphore_give(g_ctx_lock);
    return FMRB_OK;
}

/* ---- telling the host and the app about a window's new place and size.
 * Called with g_ctx_lock held, after the context was changed. */

// Show the canvas at the window's position.
static void send_present(const fmrb_app_task_context_t *ctx)
{
    // Send PRESENT command to Host to reflect new position immediately.
    // Not fmrb_gfx_submit(): this runs on the kernel task on behalf of another
    // app and holds g_ctx_lock, so it must not block on the app flow-control
    // semaphore, and the message comes from the kernel rather than the app.
    gfx_cmd_t cmd;
    fmrb_gfx_cmd_present(&cmd, ctx->canvas_id, (int16_t)ctx->window_pos_x, (int16_t)ctx->window_pos_y,
                         0xFF);  // 0xFF = no transparency

    fmrb_msg_t msg = {
        .type = FMRB_MSG_TYPE_APP_GFX,
        .src_pid = PROC_ID_KERNEL,
        .size = sizeof(gfx_cmd_t)
    };
    memcpy(msg.data, &cmd, sizeof(gfx_cmd_t));

    fmrb_err_t ret = fmrb_msg_send(PROC_ID_HOST, &msg, 100);

    if (ret != FMRB_OK) {
        FMRB_LOGW(TAG, "Failed to send PRESENT command to Host: %d", ret);
    }
}

// The canvas's active area and place.
static void send_update_window(const fmrb_app_task_context_t *ctx)
{
    // Send UPDATE_WINDOW command to Host to update canvas active size
    fmrb_link_graphics_update_window_t update_cmd = {
        .canvas_id = ctx->canvas_id,
        .x = (int32_t)ctx->window_pos_x,
        .y = (int32_t)ctx->window_pos_y,
        .width = (int32_t)ctx->window_width,
        .height = (int32_t)ctx->window_height
    };

    fmrb_err_t ret = fmrb_transport_send(
        FMRB_LINK_TYPE_GRAPHICS,
        FMRB_LINK_GFX_UPDATE_WINDOW,
        (const uint8_t*)&update_cmd,
        sizeof(update_cmd),
        FMRB_TRANSPORT_TIMEOUT_DEFAULT
    );

    if (ret != FMRB_OK) {
        FMRB_LOGW(TAG, "Failed to send UPDATE_WINDOW command to Host: %d", ret);
    }
}

// The app's "resize" control message, with the context's size.
static void send_resize(const fmrb_app_task_context_t *ctx)
{
    uint8_t pid = (uint8_t)ctx->app_id;
    uint16_t width = ctx->window_width;
    uint16_t height = ctx->window_height;

    // Send resize event message to app (APP_CONTROL message)
    // Format: msgpack {"cmd": "resize", "width": xxx, "height": yyy}
    fmrb_msg_t resize_msg = {
        .type = FMRB_MSG_TYPE_APP_CONTROL,
        .src_pid = PROC_ID_KERNEL,
        .size = 0
    };

    // Create msgpack data manually
    uint8_t* data = resize_msg.data;
    size_t pos = 0;

    // Map with 3 elements (fixmap | 3 = 0x83)
    data[pos++] = 0x83;

    // Key: "cmd" (fixstr | 3 = 0xA3)
    data[pos++] = 0xA3;
    data[pos++] = 'c'; data[pos++] = 'm'; data[pos++] = 'd';

    // Value: "resize" (fixstr | 6 = 0xA6)
    data[pos++] = 0xA6;
    data[pos++] = 'r'; data[pos++] = 'e'; data[pos++] = 's';
    data[pos++] = 'i'; data[pos++] = 'z'; data[pos++] = 'e';

    // Key: "width" (fixstr | 5 = 0xA5)
    data[pos++] = 0xA5;
    data[pos++] = 'w'; data[pos++] = 'i'; data[pos++] = 'd';
    data[pos++] = 't'; data[pos++] = 'h';

    // Value: width (uint16)
    data[pos++] = 0xCD;  // uint16
    data[pos++] = (width >> 8) & 0xFF;
    data[pos++] = width & 0xFF;

    // Key: "height" (fixstr | 6 = 0xA6)
    data[pos++] = 0xA6;
    data[pos++] = 'h'; data[pos++] = 'e'; data[pos++] = 'i';
    data[pos++] = 'g'; data[pos++] = 'h'; data[pos++] = 't';

    // Value: height (uint16)
    data[pos++] = 0xCD;  // uint16
    data[pos++] = (height >> 8) & 0xFF;
    data[pos++] = height & 0xFF;

    resize_msg.size = pos;

    fmrb_err_t ret = fmrb_msg_send(pid, &resize_msg, 100);
    if (ret != FMRB_OK) {
        FMRB_LOGW(TAG, "Failed to send resize event to app PID %d: %d", pid, ret);
    } else {
        FMRB_LOGD(TAG, "Resize event sent to app PID %d", pid);
    }
}

// Not below the app's smallest size (fallback: global 64x64).
static void clamp_window_size(const fmrb_app_task_context_t *ctx, uint16_t *width, uint16_t *height)
{
    uint16_t min_w = ctx->min_window_width  > 0 ? ctx->min_window_width  : 64;
    uint16_t min_h = ctx->min_window_height > 0 ? ctx->min_window_height : 64;
    if (*width  < min_w) *width  = min_w;
    if (*height < min_h) *height = min_h;
}

/**
 * Update window position for drag and drop
 * System/gui_app cannot be moved
 */
fmrb_err_t fmrb_app_update_window_position(uint8_t pid, uint16_t x, uint16_t y) {
    if (pid >= FMRB_MAX_APPS) {
        return FMRB_ERR_INVALID_PARAM;
    }

    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);

    fmrb_app_task_context_t* ctx = &g_ctx_pool[pid];

    // Check if target app exists and has a window
    if (ctx->state != PROC_STATE_RUNNING && ctx->state != PROC_STATE_SUSPENDED) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_STATE;
    }

    if (ctx->headless) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_PARAM;
    }

    // system_gui cannot be moved
    if (strcmp(ctx->app_name, "system_desktop") == 0) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_PARAM;
    }

    // Update position
    ctx->window_pos_x = x;
    ctx->window_pos_y = y;
    g_window_gen++;

    send_present(ctx);

    fmrb_semaphore_give(g_ctx_lock);
    return FMRB_OK;
}

uint32_t fmrb_app_window_list_gen(void) {
    return g_window_gen;
}

void fmrb_app_window_moved(void) {
    g_window_gen++;
}

// Size of one entry of a hit shape, header and mask rows, or 0 when it is
// malformed or runs past the end (see fmrb_app.h).
static size_t hit_entry_size(const uint8_t *p, size_t remain) {
    if (remain < FMRB_HIT_ENTRY_HDR) return 0;
    uint8_t kind = p[0] & (uint8_t)~FMRB_HIT_HIDDEN;
    if (kind == FMRB_HIT_KIND_RECT) return FMRB_HIT_ENTRY_HDR;
    if (kind != FMRB_HIT_KIND_MASK || p[1] == 0) return 0;
    uint16_t w = (uint16_t)(p[6] | (p[7] << 8));
    uint16_t h = (uint16_t)(p[8] | (p[9] << 8));
    size_t size = FMRB_HIT_ENTRY_HDR + (size_t)h * (size_t)((w + 7) / 8);
    return size <= remain ? size : 0;
}

static bool hit_entry_contains(const uint8_t *p, int32_t x, int32_t y) {
    if (p[0] & FMRB_HIT_HIDDEN) return false;
    int32_t ex = (int16_t)(p[2] | (p[3] << 8));
    int32_t ey = (int16_t)(p[4] | (p[5] << 8));
    int32_t w = (uint16_t)(p[6] | (p[7] << 8));
    int32_t h = (uint16_t)(p[8] | (p[9] << 8));
    if (x < ex || y < ey) return false;
    if ((p[0] & (uint8_t)~FMRB_HIT_HIDDEN) == FMRB_HIT_KIND_RECT) {
        return x < ex + w && y < ey + h;
    }
    int32_t cx = (x - ex) / p[1];
    int32_t cy = (y - ey) / p[1];
    if (cx >= w || cy >= h) return false;
    const uint8_t *row = p + FMRB_HIT_ENTRY_HDR + (size_t)cy * (size_t)((w + 7) / 8);
    return (row[cx >> 3] & (0x80 >> (cx & 7))) != 0;
}

fmrb_err_t fmrb_app_set_hit_shape(uint8_t pid, const uint8_t *data, size_t len) {
    if (pid >= FMRB_MAX_APPS || len > FMRB_HIT_SHAPE_MAX || (len > 0 && !data)) {
        return FMRB_ERR_INVALID_PARAM;
    }
    size_t off = 0;
    while (off < len) {
        size_t n = hit_entry_size(data + off, len - off);
        if (n == 0) return FMRB_ERR_INVALID_PARAM;
        off += n;
    }
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    if (len > 0) memcpy(g_hit_shape[pid], data, len);
    g_hit_shape_len[pid] = (uint16_t)len;
    fmrb_semaphore_give(g_ctx_lock);
    return FMRB_OK;
}

bool fmrb_app_hit_shape_place_sprite(uint8_t pid, uint16_t sprite_id,
                                     int16_t x, int16_t y, bool visible) {
    if (pid >= FMRB_MAX_APPS || sprite_id == 0) return false;
    bool found = false;
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    uint8_t *base = g_hit_shape[pid];
    size_t len = g_hit_shape_len[pid];
    size_t off = 0;
    while (off < len) {
        uint8_t *p = base + off;
        size_t n = hit_entry_size(p, len - off);
        if (n == 0) break;  // validated when set; never happens
        if ((uint16_t)(p[10] | (p[11] << 8)) == sprite_id) {
            p[2] = (uint8_t)(x & 0xFF);
            p[3] = (uint8_t)((x >> 8) & 0xFF);
            p[4] = (uint8_t)(y & 0xFF);
            p[5] = (uint8_t)((y >> 8) & 0xFF);
            p[0] = visible ? (uint8_t)(p[0] & (uint8_t)~FMRB_HIT_HIDDEN)
                           : (uint8_t)(p[0] | FMRB_HIT_HIDDEN);
            found = true;
        }
        off += n;
    }
    fmrb_semaphore_give(g_ctx_lock);
    return found;
}

bool fmrb_app_window_hit_at(uint8_t pid, int16_t x, int16_t y) {
    if (pid >= FMRB_MAX_APPS) return true;
    bool hit = true;
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    const fmrb_app_task_context_t *ctx = &g_ctx_pool[pid];
    size_t len = g_hit_shape_len[pid];
    if (ctx->frameless && !ctx->fullscreen && len > 0) {
        hit = false;
        const uint8_t *base = g_hit_shape[pid];
        size_t off = 0;
        while (off < len && !hit) {
            size_t n = hit_entry_size(base + off, len - off);
            if (n == 0) break;
            hit = hit_entry_contains(base + off, x, y);
            off += n;
        }
    }
    fmrb_semaphore_give(g_ctx_lock);
    return hit;
}

/**
 * Update window size for resize operation
 * System/gui_app cannot be resized
 * Minimum size constraints: 64x64 pixels
 */
fmrb_err_t fmrb_app_update_window_size(uint8_t pid, uint16_t width, uint16_t height) {
    if (pid >= FMRB_MAX_APPS) {
        return FMRB_ERR_INVALID_PARAM;
    }

    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);

    fmrb_app_task_context_t* ctx = &g_ctx_pool[pid];

    // Check if target app exists and has a window
    if (ctx->state != PROC_STATE_RUNNING && ctx->state != PROC_STATE_SUSPENDED) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_STATE;
    }

    if (ctx->headless) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_PARAM;
    }

    // Only resizable windows can be resized
    if (!ctx->resizable) {
        fmrb_semaphore_give(g_ctx_lock);
        FMRB_LOGW(TAG, "Window '%s' is not resizable", ctx->app_name);
        return FMRB_ERR_NOT_SUPPORTED;
    }

    clamp_window_size(ctx, &width, &height);

    // Update size
    ctx->window_width = width;
    ctx->window_height = height;

    FMRB_LOGD(TAG, "Window '%s' (PID %d) resized to %dx%d",
              ctx->app_name, pid, width, height);

    send_update_window(ctx);
    send_resize(ctx);

    fmrb_semaphore_give(g_ctx_lock);
    return FMRB_OK;
}

void fmrb_app_place_window_locked(fmrb_app_task_context_t *ctx, uint16_t x, uint16_t y,
                                  uint16_t width, uint16_t height)
{
    clamp_window_size(ctx, &width, &height);
    ctx->window_pos_x = x;
    ctx->window_pos_y = y;
    ctx->window_width = width;
    ctx->window_height = height;
    g_window_gen++;
    // UPDATE_WINDOW carries the place too. No PRESENT: the canvas holds the
    // picture of the old size until the app redraws it.
    send_update_window(ctx);
}

void fmrb_app_tell_resized_locked(const fmrb_app_task_context_t *ctx)
{
    send_resize(ctx);
}

/**
 * Switch a running app between windowed and fullscreen.
 *
 * The window mode used to be fixed at spawn time, so "open the editor in a
 * window and press F11" meant respawning it and losing the buffer. This keeps
 * the same VM: only the context flags, the window geometry and the canvas's
 * active area change, and the app is told so it can re-derive its layout.
 *
 * Unlike fmrb_app_update_window_size this does not require a resizable window --
 * going fullscreen is not the user dragging a corner, and an app that is
 * fullscreen-only in its window mode still has to be able to come back.
 *
 * fullscreen_switchable follows the flag: an app that asked for fullscreen at
 * runtime can always be asked to leave it again (Ctrl+Tab park).
 */
fmrb_err_t fmrb_app_set_fullscreen(uint8_t pid, bool on, uint16_t width, uint16_t height)
{
    if (pid >= FMRB_MAX_APPS) {
        return FMRB_ERR_INVALID_PARAM;
    }

    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);

    fmrb_app_task_context_t* ctx = &g_ctx_pool[pid];
    if (ctx->state != PROC_STATE_RUNNING && ctx->state != PROC_STATE_SUSPENDED) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_STATE;
    }
    if (ctx->headless) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_PARAM;
    }

    ctx->fullscreen = on;
    ctx->fullscreen_switchable = on;
    ctx->window_width = width;
    ctx->window_height = height;
    if (on) {
        ctx->window_pos_x = 0;
        ctx->window_pos_y = 0;
    }

    fmrb_link_graphics_update_window_t update_cmd = {
        .canvas_id = ctx->canvas_id,
        .x = (int32_t)ctx->window_pos_x,
        .y = (int32_t)ctx->window_pos_y,
        .width = (int32_t)width,
        .height = (int32_t)height
    };
    const char* name = ctx->app_name;

    fmrb_err_t ret = fmrb_transport_send(
        FMRB_LINK_TYPE_GRAPHICS,
        FMRB_LINK_GFX_UPDATE_WINDOW,
        (const uint8_t*)&update_cmd,
        sizeof(update_cmd),
        FMRB_TRANSPORT_TIMEOUT_DEFAULT
    );
    if (ret != FMRB_OK) {
        FMRB_LOGW(TAG, "Failed to send UPDATE_WINDOW command to Host: %d", ret);
    }

    // msgpack {"cmd":"resize","width":w,"height":h,"fullscreen":bool}. The app's
    // message loop keys the user-area geometry off that last field, so the frame
    // and the title bar appear and disappear with the mode.
    fmrb_msg_t resize_msg = {
        .type = FMRB_MSG_TYPE_APP_CONTROL,
        .src_pid = PROC_ID_KERNEL,
        .size = 0
    };
    uint8_t* data = resize_msg.data;
    size_t pos = 0;
    data[pos++] = 0x84;  // fixmap 4
    data[pos++] = 0xA3; data[pos++] = 'c'; data[pos++] = 'm'; data[pos++] = 'd';
    data[pos++] = 0xA6;
    data[pos++] = 'r'; data[pos++] = 'e'; data[pos++] = 's';
    data[pos++] = 'i'; data[pos++] = 'z'; data[pos++] = 'e';
    data[pos++] = 0xA5;
    data[pos++] = 'w'; data[pos++] = 'i'; data[pos++] = 'd';
    data[pos++] = 't'; data[pos++] = 'h';
    data[pos++] = 0xCD;
    data[pos++] = (width >> 8) & 0xFF;
    data[pos++] = width & 0xFF;
    data[pos++] = 0xA6;
    data[pos++] = 'h'; data[pos++] = 'e'; data[pos++] = 'i';
    data[pos++] = 'g'; data[pos++] = 'h'; data[pos++] = 't';
    data[pos++] = 0xCD;
    data[pos++] = (height >> 8) & 0xFF;
    data[pos++] = height & 0xFF;
    data[pos++] = 0xAA;  // fixstr 10
    memcpy(&data[pos], "fullscreen", 10); pos += 10;
    data[pos++] = on ? 0xC3 : 0xC2;  // true / false
    resize_msg.size = pos;

    ret = fmrb_msg_send(pid, &resize_msg, 100);
    if (ret != FMRB_OK) {
        FMRB_LOGW(TAG, "Failed to send fullscreen resize to app PID %d: %d", pid, ret);
    }

    FMRB_LOGI(TAG, "Window '%s' (PID %d) %s at %dx%d",
              name, pid, on ? "fullscreen" : "windowed", width, height);

    fmrb_semaphore_give(g_ctx_lock);
    return FMRB_OK;
}

/**
 * SET_SCREEN_MODE for one app's main canvas (see fmrb_app.h). Sent straight
 * on the link, like UPDATE_WINDOW above, so it keeps its place relative to the
 * resize the caller sends next to it.
 */
fmrb_err_t fmrb_app_set_screen_mode(uint8_t pid, uint16_t width, uint16_t height)
{
#if defined(FMRB_HAS_LOCAL_DISPLAY) || defined(FMRB_PLATFORM_HOSTED) || \
    (defined(CONFIG_IDF_TARGET_LINUX) && defined(FMRB_HW_FAMILY_MODERN))
    // The input sources read the screen size from here (touch, USB mouse,
    // remote input), so it follows the request before the display has even
    // switched: the cursor is rescaled at once and the next move lands in the
    // new coordinates. Going back is recorded even when the owner is already
    // gone -- the display returns to the base screen by itself then, and this
    // is the only place that tells the input sources so.
    const bool to_base = (width == 0 || height == 0);
    fmrb_host_set_screen_size(to_base ? 0 : width, to_base ? 0 : height);

    if (pid >= FMRB_MAX_APPS) {
        return FMRB_ERR_INVALID_PARAM;
    }

    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    fmrb_app_task_context_t* ctx = &g_ctx_pool[pid];
    if (ctx->state != PROC_STATE_RUNNING && ctx->state != PROC_STATE_SUSPENDED) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_STATE;
    }
    if (ctx->headless || ctx->canvas_id == 0) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_PARAM;
    }
    fmrb_link_graphics_set_screen_mode_t cmd = {
        .owner_canvas_id = ctx->canvas_id,
        .width = width,
        .height = height,
        .flags = 0
    };
    fmrb_semaphore_give(g_ctx_lock);

    fmrb_err_t ret = fmrb_transport_send(
        FMRB_LINK_TYPE_GRAPHICS,
        FMRB_LINK_GFX_SET_SCREEN_MODE,
        (const uint8_t*)&cmd,
        sizeof(cmd),
        FMRB_TRANSPORT_TIMEOUT_DEFAULT
    );
    if (ret != FMRB_OK) {
        FMRB_LOGW(TAG, "Failed to send SET_SCREEN_MODE: %d", ret);
        return ret;
    }
    FMRB_LOGI(TAG, "Screen mode for PID %d (canvas %u): %ux%u",
              pid, cmd.owner_canvas_id, width, height);
    return FMRB_OK;
#else
    (void)pid; (void)width; (void)height;
    return FMRB_ERR_NOT_SUPPORTED;
#endif
}

bool fmrb_app_screen_mode_size(uint8_t flags, uint16_t *width, uint16_t *height)
{
#if defined(FMRB_HAS_LOCAL_DISPLAY) || defined(FMRB_PLATFORM_HOSTED) || \
    (defined(CONFIG_IDF_TARGET_LINUX) && defined(FMRB_HW_FAMILY_MODERN))
#if defined(CONFIG_IDF_TARGET_LINUX) && !defined(FMRB_PLATFORM_HOSTED)
    // The Modern simulator: graphics-audio draws the screen, and only one
    // that says it knows SET_SCREEN_MODE (its INIT_DISPLAY ACK) can be asked
    // for another screen -- an older one would draw 640x360 canvases past its
    // buffers. Not the hosted builds (browser, native): they define
    // CONFIG_IDF_TARGET_LINUX too, but their screen is display_local, whose
    // INIT_DISPLAY ACK carries no capability byte and which always knows the mode.
    if (!(fmrb_host_display_caps() & FMRB_LINK_DISPLAY_CAP_SCREEN_MODE)) {
        (void)flags; (void)width; (void)height;
        return false;
    }
#endif
    // Not FMRB_HW_FAMILY_MODERN alone: that one is also set for a Linux
    // simulator, which needs the capability check above as well.
    const fmrb_system_config_t *conf = fmrb_kernel_get_config();
    if (conf && conf->display_width == FMRB_MODERN_STD_W &&
        conf->display_height == FMRB_MODERN_STD_H) {
        // The standard screen: an app laid out for 640x360 gets that screen.
        if (flags & FMRB_FULLSCREEN_HIRES) {
            if (width)  *width  = FMRB_MODERN_HIGH_W;
            if (height) *height = FMRB_MODERN_HIGH_H;
            return true;
        }
    }
    // The high-resolution screen (doc/modern_resolution): an app that
    // declares neither 640x360 nor any size was laid out for 426x240, and
    // gets that screen rather than the corner of this one. The other two
    // take this screen as it is, without a mode switch.
    if (fmrb_app_high_screen_switches_down() &&
        (flags & (FMRB_FULLSCREEN_HIRES | FMRB_FULLSCREEN_ANY_SIZE)) == 0) {
        if (width)  *width  = FMRB_MODERN_STD_W;
        if (height) *height = FMRB_MODERN_STD_H;
        return true;
    }
#endif
    (void)flags; (void)width; (void)height;
    return false;
}

bool fmrb_app_high_screen_switches_down(void)
{
    const fmrb_system_config_t *conf = fmrb_kernel_get_config();
    if (conf == NULL || conf->display_width != FMRB_MODERN_HIGH_W ||
        conf->display_height != FMRB_MODERN_HIGH_H) {
        return false;
    }
#if defined(FMRB_MODERN_RESOLUTIONS)
    // Chosen in Config on a Modern board or the Modern simulator.
    return true;
#elif defined(FMRB_PLATFORM_NATIVE)
    // The native machine's fixed 640x360 form (screen.form = "640x360"), as
    // on the P4-Nano (doc/ai_app_dev D2c). Not the compositor's output that
    // happens to come out at 640x360: there a plain fullscreen app keeps
    // Modern's 426x240 by itself, shown alone (fullscreen_w, L9e).
    return fmrb_kernel_native_machine()->fullscreen_w == 0;
#else
    // The browser's 640x360 page, as on the P4-Nano: the page draws the
    // 426x240 frame into the 640x360 box (both 16:9), so only the
    // framebuffer changes.
    return true;
#endif
}

bool fmrb_app_pid_screen_mode_size(uint8_t pid, uint16_t *width, uint16_t *height)
{
    if (pid >= FMRB_MAX_APPS) return false;
    uint8_t flags = 0;
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    const bool found = g_ctx_pool[pid].state != PROC_STATE_FREE;
    if (found) flags = g_ctx_pool[pid].fullscreen_flags;
    fmrb_semaphore_give(g_ctx_lock);
    return found && fmrb_app_screen_mode_size(flags, width, height);
}

void fmrb_app_fullscreen_size_for(uint8_t flags, uint16_t *width, uint16_t *height)
{
    if (fmrb_app_screen_mode_size(flags, width, height)) {
        return;
    }
#if defined(FMRB_PLATFORM_NATIVE)
    // The compositor's screen wider than Modern's (doc/linux_native L9e): a
    // plain fullscreen app keeps Modern's 426x240 (fullscreen_w), and there
    // is no mode to switch to. An app laid out for 640x360 gets that where it
    // fits, and is shown alone at the output's largest whole scale like any
    // fullscreen app smaller than the screen; one that also lays itself out
    // at any size takes the whole screen.
    const fmrb_native_machine_conf_t *m = fmrb_kernel_native_machine();
    const fmrb_system_config_t *conf = fmrb_kernel_get_config();
    if ((flags & FMRB_FULLSCREEN_HIRES) && m->fullscreen_w > 0 && conf != NULL) {
        uint16_t sw = (uint16_t)(conf->display_width - conf->display_margin_x);
        uint16_t sh = (uint16_t)(conf->display_height - conf->display_margin_y);
        if (flags & FMRB_FULLSCREEN_ANY_SIZE) {
            *width = sw;
            *height = sh;
            return;
        }
        if (sw >= 640 && sh >= 360) {
            *width = 640;
            *height = 360;
            return;
        }
    }
#endif
    fmrb_kernel_fullscreen_size(width, height);
}

bool fmrb_app_canvas_fullscreen(uint16_t canvas_id)
{
    if (canvas_id == 0) return false;
    // Without the lock: asked by the display task with every frame, and a
    // task waiting on the display may hold it. A slot changing meanwhile
    // gives the old answer or the new one, either of them right for a frame.
    for (int i = 0; i < FMRB_MAX_APPS; i++) {
        const volatile fmrb_app_task_context_t *ctx = &g_ctx_pool[i];
        if (ctx->state != PROC_STATE_FREE && ctx->canvas_id == canvas_id) return ctx->fullscreen;
    }
    return false;
}

bool fmrb_app_canvas_extra_of(uint16_t main_canvas_id, uint16_t canvas_id)
{
    if (main_canvas_id == 0 || canvas_id == 0) return false;
    // Without the lock, for the same reason as fmrb_app_canvas_fullscreen.
    for (int i = 0; i < FMRB_MAX_APPS; i++) {
        const volatile fmrb_app_task_context_t *ctx = &g_ctx_pool[i];
        if (ctx->state == PROC_STATE_FREE || ctx->canvas_id != main_canvas_id) continue;
        for (int k = 0; k < FMRB_APP_EXTRA_CANVAS_SLOTS; k++) {
            if (ctx->extra_canvas_ids[k] == canvas_id) return true;
        }
        return false;
    }
    return false;
}

bool fmrb_app_fullscreen_size(uint8_t pid, uint16_t *width, uint16_t *height)
{
    uint8_t flags = 0;
    bool found = false;
    if (pid < FMRB_MAX_APPS) {
        fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
        if (g_ctx_pool[pid].state != PROC_STATE_FREE) {
            flags = g_ctx_pool[pid].fullscreen_flags;
            found = true;
        }
        fmrb_semaphore_give(g_ctx_lock);
    }
    fmrb_app_fullscreen_size_for(flags, width, height);
    return found;
}

void fmrb_app_sync_cursor(void)
{
    bool hidden = false;
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    for (int32_t i = 0; i < FMRB_MAX_APPS; i++) {
        if (g_ctx_pool[i].state == PROC_STATE_RUNNING && g_ctx_pool[i].cursor_hidden) {
            hidden = true;
            break;
        }
    }
    fmrb_semaphore_give(g_ctx_lock);
    fmrb_host_set_cursor_hidden(hidden);
}

void fmrb_app_set_cursor_visible(bool visible)
{
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (!ctx) return;
    ctx->cursor_hidden = !visible;
    fmrb_app_sync_cursor();
}
