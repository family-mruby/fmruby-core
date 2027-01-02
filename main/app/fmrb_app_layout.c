// Maximizing and half-screen windows, and the maximize button's picture (see
// fmrb_app_layout.h, doc/window_maximize/).

#include "fmrb_app_internal.h"
#include "fmrb_app_layout.h"
#include "fmrb_boundary_msg.h"
#include "fmrb_theme.h"

// (the native program's checks read this name in the log,
// test/native/wl/wl_winops_check.rb)
static const char *TAG = "winops";

// The close button the title's cover may take a part of (FmrbApp's
// constants; the pressed colour is the close button's).
#define CLOSE_BTN_CX_OFFSET 6
#define CLOSE_BTN_CY 5
#define CLOSE_BTN_R 3
#define BTN_PRESSED_COLOR 0x49
#define FRAME_CORNER_R 4

// Where the title starts, and the width of a byte of it at most (the
// built-in font's 6 px; a character of several bytes is narrower than they
// are together).
#define TITLE_X 15
#define TITLE_BYTE_W 6

// How the button was last drawn.
enum { DRAWN_NONE = 0, DRAWN_MAX, DRAWN_BACK };

typedef struct {
    uint32_t gen;               // the app's context generation (slot reuse)
    fmrb_layout_state_t st;
    uint8_t drawn;
    bool pressed;
} slot_t;

// One per app slot, under g_ctx_lock. PSRAM: internal RAM does not grow.
FMRB_EXT_RAM_BSS_ATTR static slot_t s_slot[FMRB_MAX_APPS];

// g_ctx_lock held.
static slot_t *slot_of(const fmrb_app_task_context_t *ctx)
{
    slot_t *sl = &s_slot[ctx - g_ctx_pool];
    if (sl->gen != ctx->gen) {
        memset(sl, 0, sizeof(*sl));
        sl->gen = ctx->gen;
    }
    return sl;
}

static fmrb_layout_rect_t rect_of(const fmrb_app_task_context_t *ctx)
{
    return (fmrb_layout_rect_t){ ctx->window_pos_x, ctx->window_pos_y, ctx->window_width, ctx->window_height };
}

// A window these operations are for.
static bool can_lay_out(const fmrb_app_task_context_t *ctx)
{
    return (ctx->state == PROC_STATE_RUNNING || ctx->state == PROC_STATE_SUSPENDED) && !ctx->headless &&
           ctx->window_width > 0 && ctx->window_height > 0 && ctx->resizable && !ctx->fullscreen &&
           strcmp(ctx->app_name, "system_desktop") != 0;
}

static const char *layout_name(fmrb_layout_t l)
{
    switch (l) {
    case FMRB_LAYOUT_MAX: return "maximized";
    case FMRB_LAYOUT_LEFT: return "on the left half";
    case FMRB_LAYOUT_RIGHT: return "on the right half";
    default: return "back";
    }
}

// {"cmd" => "moved", "x", "y"}, as the kernel's notify_moved sends it at the
// end of a drag. The BASIC runtime has no base to take it.
static void send_moved(const fmrb_app_task_context_t *ctx)
{
    if (ctx->vm_type == FMRB_VM_TYPE_BASIC) return;
    fmrb_msg_t msg = { .type = FMRB_MSG_TYPE_APP_CONTROL, .src_pid = PROC_ID_KERNEL };
    mp_out_t out = { .buf = msg.data, .cap = FMRB_MAX_MSG_PAYLOAD_SIZE };
    put_byte(&out, 0x83);
    put_key(&out, "cmd");
    put_key(&out, "moved");
    put_key(&out, "x");
    put_int(&out, ctx->window_pos_x);
    put_key(&out, "y");
    put_int(&out, ctx->window_pos_y);
    msg.size = (uint32_t)out.len;
    fmrb_err_t ret = fmrb_msg_send(ctx->app_id, &msg, 100);
    if (ret != FMRB_OK) {
        FMRB_LOGW(TAG, "PID %d was not told its new place: %d", (int)ctx->app_id, ret);
    }
}

bool fmrb_app_layout_apply(int pid, fmrb_layout_op_t op, const char *why)
{
    const fmrb_system_config_t *conf = fmrb_kernel_get_config();
    if (pid < 0 || pid >= FMRB_MAX_APPS || g_ctx_lock == NULL || conf == NULL) return false;
    // What the desktop's canvas covers: on Retro the television cuts the edges
    // off, and the margins are not shown.
    int sw = conf->display_width - conf->display_margin_x;
    int sh = conf->display_height - conf->display_margin_y;
    if (sw <= 0 || sh <= FMRB_LAYOUT_MENU_BAR_H) return false;

    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    fmrb_app_task_context_t *ctx = &g_ctx_pool[pid];
    slot_t *sl = can_lay_out(ctx) ? slot_of(ctx) : NULL;
    fmrb_layout_rect_t cur = rect_of(ctx), to;
    fmrb_layout_t want;
    if (sl == NULL || !fmrb_layout_plan(&sl->st, cur, op, sw, sh, &want, &to)) {
        fmrb_semaphore_give(g_ctx_lock);
        return false;
    }
    fmrb_app_place_window_locked(ctx, (uint16_t)to.x, (uint16_t)to.y, (uint16_t)to.w, (uint16_t)to.h);
    fmrb_layout_rect_t got = rect_of(ctx);
    // Noted before the app hears of the new size: it draws its frame again
    // then, with the button's new picture (so "moved" has nothing to redraw).
    fmrb_layout_done(&sl->st, cur, want, got);
    sl->drawn = want == FMRB_LAYOUT_MAX ? DRAWN_BACK : DRAWN_MAX;
    fmrb_app_tell_resized_locked(ctx);
    if (got.x != cur.x || got.y != cur.y) send_moved(ctx);
    FMRB_LOGI(TAG, "PID %d '%s' %s: %dx%d at (%d,%d) (%s)", pid, ctx->app_name, layout_name(want),
              got.w, got.h, got.x, got.y, why ? why : "");
    fmrb_semaphore_give(g_ctx_lock);
    return true;
}

fmrb_layout_t fmrb_app_layout_get(int pid)
{
    if (pid < 0 || pid >= FMRB_MAX_APPS || g_ctx_lock == NULL) return FMRB_LAYOUT_NONE;
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    const fmrb_app_task_context_t *ctx = &g_ctx_pool[pid];
    fmrb_layout_t l = can_lay_out(ctx) ? fmrb_layout_now(&slot_of(ctx)->st, rect_of(ctx)) : FMRB_LAYOUT_NONE;
    fmrb_semaphore_give(g_ctx_lock);
    return l;
}

/* ---- the button ---------------------------------------------------------- */

static void rect(const fmrb_app_task_context_t *ctx, int x, int y, int w, int h, fmrb_color_t c, bool filled)
{
    gfx_cmd_t cmd;
    fmrb_gfx_cmd_rect(&cmd, ctx->canvas_id, (int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h, c, filled);
    fmrb_gfx_submit_from(ctx, &cmd);
}

// The picture: a square outline, or two of them when the window is maximized
// (the button puts it back then).
static void draw_icon(const fmrb_app_task_context_t *ctx, uint8_t drawn, fmrb_color_t ink, bool clear)
{
    fmrb_color_t bar = fmrb_theme_get()->menu_bg;
    int x = ctx->window_width - FMRB_MAX_BTN_CX_OFFSET - FMRB_MAX_BTN_SIZE / 2;
    int y = FMRB_MAX_BTN_CY - FMRB_MAX_BTN_SIZE / 2;
    int n = FMRB_MAX_BTN_SIZE;
    if (clear) rect(ctx, x, y, n, n, bar, true);
    if (drawn == DRAWN_BACK) {
        rect(ctx, x + 2, y, n - 2, n - 2, ink, false);
        rect(ctx, x, y + 2, n - 2, n - 2, bar, true);
        rect(ctx, x, y + 2, n - 2, n - 2, ink, false);
    } else {
        rect(ctx, x, y, n, n, ink, false);
    }
}

// Show what was drawn outside the app's own drawing. The border first, as the
// boundary's present does: the app may have drawn over its corners since.
static void present(const fmrb_app_task_context_t *ctx)
{
    gfx_cmd_t cmd;
    fmrb_gfx_cmd_round_rect(&cmd, ctx->canvas_id, 0, 0, (int16_t)ctx->window_width, (int16_t)ctx->window_height,
                            FRAME_CORNER_R, fmrb_theme_get()->border, false);
    fmrb_gfx_submit_from(ctx, &cmd);
    fmrb_gfx_cmd_present(&cmd, ctx->canvas_id, (int16_t)ctx->window_pos_x, (int16_t)ctx->window_pos_y, 0xFF);
    fmrb_gfx_submit_present(ctx, &cmd);
}

// The calling app's slot and how its button should look now. NULL when its
// window has no button.
static slot_t *my_button(fmrb_app_task_context_t **out, uint8_t *look)
{
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (!ctx || ctx->frameless || g_ctx_lock == NULL) return NULL;
    slot_t *sl = NULL;
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    if (can_lay_out(ctx)) {
        sl = slot_of(ctx);
        *look = fmrb_layout_now(&sl->st, rect_of(ctx)) == FMRB_LAYOUT_MAX ? DRAWN_BACK : DRAWN_MAX;
    }
    fmrb_semaphore_give(g_ctx_lock);
    *out = ctx;
    return sl;
}

void fmrb_app_max_button_draw(void)
{
    fmrb_app_task_context_t *ctx;
    uint8_t look;
    slot_t *sl = my_button(&ctx, &look);
    if (sl == NULL) return;
    const fmrb_theme_t *t = fmrb_theme_get();
    int w = ctx->window_width;
    int left = w - FMRB_MAX_BTN_CX_OFFSET - FMRB_MAX_BTN_SIZE / 2 - 3;
    if (TITLE_X + (int)strlen(ctx->app_name) * TITLE_BYTE_W > left) {
        // The title runs under the buttons: the bar's colour over its end (the
        // rounded corner's column left alone), and the close button again.
        rect(ctx, left, 2, w - 2 - left, 1, t->menu_bg, true);
        rect(ctx, left, 3, w - 1 - left, 7, t->menu_bg, true);
        gfx_cmd_t cmd;
        fmrb_gfx_cmd_circle(&cmd, ctx->canvas_id, (int16_t)(w - CLOSE_BTN_CX_OFFSET), CLOSE_BTN_CY, CLOSE_BTN_R,
                            t->text_light, true);
        fmrb_gfx_submit_from(ctx, &cmd);
    }
    draw_icon(ctx, look, sl->pressed ? BTN_PRESSED_COLOR : t->text_light, false);
    sl->drawn = look;
}

void fmrb_app_max_button_event(bool down, int wx, int wy)
{
    fmrb_app_task_context_t *ctx;
    uint8_t look;
    slot_t *sl = my_button(&ctx, &look);
    if (sl == NULL) return;
    if (down ? !fmrb_layout_on_button(wx, wy, ctx->window_width) : !sl->pressed) return;
    sl->pressed = down;
    draw_icon(ctx, look, down ? BTN_PRESSED_COLOR : fmrb_theme_get()->text_light, true);
    sl->drawn = look;
    present(ctx);
}

void fmrb_app_max_button_refresh(void)
{
    fmrb_app_task_context_t *ctx;
    uint8_t look;
    slot_t *sl = my_button(&ctx, &look);
    // Not drawn yet: the frame will draw it.
    if (sl == NULL || sl->drawn == DRAWN_NONE || sl->drawn == look) return;
    draw_icon(ctx, look, fmrb_theme_get()->text_light, true);
    sl->drawn = look;
    present(ctx);
}
