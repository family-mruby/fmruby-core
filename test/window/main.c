// Host test of the window layouts' arithmetic (main/app/fmrb_layout_geom.c,
// doc/window_maximize): the work area and its halves, the maximize button's
// place, and what is remembered of a window over a row of operations, moves
// and resizes. Run by test/window/run.rb.

#include <stdio.h>

#include "fmrb_layout_geom.h"

static int g_count, g_fail;

#define CHECK(cond, ...)                                                                                     \
    do {                                                                                                     \
        g_count++;                                                                                           \
        if (!(cond)) {                                                                                       \
            g_fail++;                                                                                        \
            printf("%s:%d: %s -- ", __FILE__, __LINE__, #cond);                                              \
            printf(__VA_ARGS__);                                                                             \
            printf("\n");                                                                                    \
        }                                                                                                    \
    } while (0)

static bool is(fmrb_layout_rect_t r, int x, int y, int w, int h)
{
    return r.x == x && r.y == y && r.w == w && r.h == h;
}

static void test_rects(void)
{
    fmrb_layout_rect_t m = fmrb_layout_rect(FMRB_LAYOUT_MAX, 426, 240);
    CHECK(is(m, 0, 13, 426, 227), "max %d,%d %dx%d", m.x, m.y, m.w, m.h);
    m = fmrb_layout_rect(FMRB_LAYOUT_MAX, 318, 224);
    CHECK(is(m, 0, 13, 318, 211), "max on Retro %d,%d %dx%d", m.x, m.y, m.w, m.h);
    fmrb_layout_rect_t l = fmrb_layout_rect(FMRB_LAYOUT_LEFT, 427, 240);
    fmrb_layout_rect_t r = fmrb_layout_rect(FMRB_LAYOUT_RIGHT, 427, 240);
    CHECK(is(l, 0, 13, 213, 227) && is(r, 213, 13, 214, 227), "halves %d+%d", l.w, r.w);
    m = fmrb_layout_rect(FMRB_LAYOUT_MAX, 640, 400);
    CHECK(m.w == 640 && m.h == 387, "a wide screen %dx%d", m.w, m.h);
}

static void test_button(void)
{
    // A window 200 wide: the middle at 183, the reach 5; the close button's
    // reach starts at 189.
    CHECK(fmrb_layout_on_button(183, 5, 200), "the middle");
    CHECK(fmrb_layout_on_button(178, 0, 200) && fmrb_layout_on_button(188, 10, 200), "the corners");
    CHECK(!fmrb_layout_on_button(177, 5, 200) && !fmrb_layout_on_button(189, 5, 200), "left and right of it");
    CHECK(!fmrb_layout_on_button(183, 11, 200) && !fmrb_layout_on_button(183, -1, 200), "under and over it");
}

// One window on a 426x240 screen, min_w x min_h its smallest size.
typedef struct {
    fmrb_layout_state_t st;
    fmrb_layout_rect_t cur;
    int min_w, min_h;
} win_t;

static bool apply(win_t *w, fmrb_layout_op_t op)
{
    fmrb_layout_t want;
    fmrb_layout_rect_t to;
    if (!fmrb_layout_plan(&w->st, w->cur, op, 426, 240, &want, &to)) return false;
    fmrb_layout_rect_t got = to;
    if (got.w < w->min_w) got.w = w->min_w;
    if (got.h < w->min_h) got.h = w->min_h;
    fmrb_layout_done(&w->st, w->cur, want, got);
    w->cur = got;
    return true;
}

static void test_state(void)
{
    win_t w = { .cur = { 30, 40, 200, 150 } };
    CHECK(fmrb_layout_now(&w.st, w.cur) == FMRB_LAYOUT_NONE, "new: as it was made");
    CHECK(!apply(&w, FMRB_LAYOUT_DO_RESTORE), "nothing to put back");

    // Maximize and back.
    CHECK(apply(&w, FMRB_LAYOUT_DO_TOGGLE) && is(w.cur, 0, 13, 426, 227), "maximized");
    CHECK(fmrb_layout_now(&w.st, w.cur) == FMRB_LAYOUT_MAX, "known as maximized");
    CHECK(!apply(&w, FMRB_LAYOUT_DO_MAX), "already maximized");
    CHECK(apply(&w, FMRB_LAYOUT_DO_TOGGLE) && is(w.cur, 30, 40, 200, 150), "back");
    CHECK(fmrb_layout_now(&w.st, w.cur) == FMRB_LAYOUT_NONE, "as the user left it");

    // Moved while maximized: no longer maximized, the old place forgotten,
    // the place it has now is the one remembered.
    apply(&w, FMRB_LAYOUT_DO_TOGGLE);
    w.cur.x = 7;
    w.cur.y = 33;
    CHECK(fmrb_layout_now(&w.st, w.cur) == FMRB_LAYOUT_NONE, "moved");
    CHECK(!apply(&w, FMRB_LAYOUT_DO_RESTORE), "moved: nothing to put back");
    CHECK(apply(&w, FMRB_LAYOUT_DO_TOGGLE) && is(w.cur, 0, 13, 426, 227), "maximized again");
    CHECK(apply(&w, FMRB_LAYOUT_DO_TOGGLE) && is(w.cur, 7, 33, 426, 227), "back to where it was moved");

    // Resized while maximized: the same.
    apply(&w, FMRB_LAYOUT_DO_TOGGLE);
    w.cur.w = 300;
    CHECK(fmrb_layout_now(&w.st, w.cur) == FMRB_LAYOUT_NONE, "resized");
    apply(&w, FMRB_LAYOUT_DO_TOGGLE);
    CHECK(apply(&w, FMRB_LAYOUT_DO_TOGGLE) && is(w.cur, 0, 13, 300, 227), "back to the size it was given");

    // From one layout to another, back to the first place.
    w = (win_t){ .cur = { 30, 40, 200, 150 } };
    CHECK(apply(&w, FMRB_LAYOUT_DO_LEFT) && is(w.cur, 0, 13, 213, 227), "left");
    CHECK(apply(&w, FMRB_LAYOUT_DO_RIGHT) && is(w.cur, 213, 13, 213, 227), "right");
    CHECK(apply(&w, FMRB_LAYOUT_DO_TOGGLE) && is(w.cur, 0, 13, 426, 227), "a half is not maximized: maximize");
    CHECK(apply(&w, FMRB_LAYOUT_DO_RESTORE) && is(w.cur, 30, 40, 200, 150), "back to the first place");

    // Fullscreen and back: another rectangle meanwhile, then the same one.
    apply(&w, FMRB_LAYOUT_DO_TOGGLE);
    fmrb_layout_rect_t max = w.cur;
    w.cur = (fmrb_layout_rect_t){ 0, 0, 640, 360 };
    CHECK(fmrb_layout_now(&w.st, w.cur) == FMRB_LAYOUT_NONE, "fullscreen: no layout");
    w.cur = max;
    CHECK(fmrb_layout_now(&w.st, w.cur) == FMRB_LAYOUT_MAX, "back from fullscreen: maximized still");
    CHECK(apply(&w, FMRB_LAYOUT_DO_TOGGLE) && is(w.cur, 30, 40, 200, 150), "and its place is remembered");

    // A window whose smallest size is larger than what it was given.
    w = (win_t){ .cur = { 5, 20, 300, 180 }, .min_w = 280, .min_h = 100 };
    CHECK(apply(&w, FMRB_LAYOUT_DO_LEFT) && w.cur.w == 280, "left, not below its smallest size");
    CHECK(fmrb_layout_now(&w.st, w.cur) == FMRB_LAYOUT_LEFT, "known by the size it got");
    CHECK(apply(&w, FMRB_LAYOUT_DO_RESTORE) && is(w.cur, 5, 20, 300, 180), "back");
}

int main(void)
{
    test_rects();
    test_button();
    test_state();
    if (g_fail) {
        printf("window layouts: %d of %d checks failed\n", g_fail, g_count);
        return 1;
    }
    printf("window layouts: %d checks passed (rectangles, the button's place, what is remembered)\n", g_count);
    return 0;
}
