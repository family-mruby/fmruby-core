/*
 * fmrb_layout_geom.c - see fmrb_layout_geom.h.
 */

#include "fmrb_layout_geom.h"

fmrb_layout_rect_t fmrb_layout_rect(fmrb_layout_t layout, int screen_w, int screen_h)
{
    fmrb_layout_rect_t r = { 0, FMRB_LAYOUT_MENU_BAR_H, screen_w, screen_h - FMRB_LAYOUT_MENU_BAR_H };
    if (r.h < 0) r.h = 0;
    int half = screen_w / 2;
    if (layout == FMRB_LAYOUT_LEFT) {
        r.w = half;
    } else if (layout == FMRB_LAYOUT_RIGHT) {
        r.x = half;
        r.w = screen_w - half;
    }
    return r;
}

static bool rect_eq(fmrb_layout_rect_t a, fmrb_layout_rect_t b)
{
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

fmrb_layout_t fmrb_layout_now(const fmrb_layout_state_t *st, fmrb_layout_rect_t cur)
{
    return rect_eq(cur, st->set) ? st->layout : FMRB_LAYOUT_NONE;
}

bool fmrb_layout_plan(const fmrb_layout_state_t *st, fmrb_layout_rect_t cur, fmrb_layout_op_t op,
                      int screen_w, int screen_h, fmrb_layout_t *want, fmrb_layout_rect_t *to)
{
    fmrb_layout_t now = fmrb_layout_now(st, cur);
    if (op == FMRB_LAYOUT_DO_TOGGLE) {
        op = now == FMRB_LAYOUT_MAX ? FMRB_LAYOUT_DO_RESTORE : FMRB_LAYOUT_DO_MAX;
    }
    switch (op) {
    case FMRB_LAYOUT_DO_MAX: *want = FMRB_LAYOUT_MAX; break;
    case FMRB_LAYOUT_DO_LEFT: *want = FMRB_LAYOUT_LEFT; break;
    case FMRB_LAYOUT_DO_RIGHT: *want = FMRB_LAYOUT_RIGHT; break;
    default: *want = FMRB_LAYOUT_NONE; break;
    }
    if (*want == now) return false;
    *to = *want == FMRB_LAYOUT_NONE ? st->saved : fmrb_layout_rect(*want, screen_w, screen_h);
    return true;
}

void fmrb_layout_done(fmrb_layout_state_t *st, fmrb_layout_rect_t cur, fmrb_layout_t want,
                      fmrb_layout_rect_t placed)
{
    if (fmrb_layout_now(st, cur) == FMRB_LAYOUT_NONE) st->saved = cur;
    st->layout = want;
    st->set = placed;
}

bool fmrb_layout_on_button(int rx, int ry, int w)
{
    int dx = rx - (w - FMRB_MAX_BTN_CX_OFFSET);
    int dy = ry - FMRB_MAX_BTN_CY;
    return dx >= -FMRB_MAX_BTN_HIT_R && dx <= FMRB_MAX_BTN_HIT_R &&
           dy >= -FMRB_MAX_BTN_HIT_R && dy <= FMRB_MAX_BTN_HIT_R;
}
