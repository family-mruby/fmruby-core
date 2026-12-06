/*
 * picoruby-fmrb-area512: Widget, AREA512's drawing parts and modals.
 *
 * Written from the C of AREA512 (https://github.com/engneer-hamachan/area512,
 * MIT License, Copyright (c) 2026 hamachang): picoruby-area512-widget's
 * area512_widget.c, the files of core/draw and core/modal.c, with the same layout,
 * sizes and colours. See a512.h.
 *
 * A modal waits for keys, which come to the app's Ruby loop: a C function
 * cannot wait for them (a task does not switch inside a C call). So the
 * modals are kept here as one open modal at a time, and the layer's Ruby
 * reads the keys and hands each one over (Widget._modal_open, _modal_key,
 * _modal_result). Widget.read_key is the layer's for the same reason.
 */
#include <string.h>

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/string.h>
#include <mruby/variable.h>

#include "a512.h"
#include "fmrb_attr.h"
#include "fmrb_gen/fmrb_boundary.h"

#define W A512_SCREEN_W
#define H A512_SCREEN_H
#define MAX_ITEMS 12
#define INPUT_MAX 64

/* ---- helpers ------------------------------------------------------------ */

int a512_vc(int y, int h)
{
    return y + (h - A512_FONT_H) / 2;
}

static int clamp(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static int th(mrb_state *mrb, a512_surf_t *s, int k)
{
    return a512_color(mrb, s, a512_theme[k]);
}

static mrb_value str_of(mrb_state *mrb, mrb_value v)
{
    return mrb_string_p(v) ? v : mrb_obj_as_string(mrb, v);
}

#define SP(v) RSTRING_PTR(v), (int)RSTRING_LEN(v)

static int tw(mrb_state *mrb, a512_surf_t *s, mrb_value str)
{
    return a512_text_width(mrb, s->font, SP(str));
}

static int color_or(mrb_state *mrb, a512_surf_t *s, mrb_value c, int k)
{
    return mrb_nil_p(c) ? th(mrb, s, k) : a512_color(mrb, s, mrb_as_int(mrb, c));
}

static int focus_color(mrb_state *mrb, a512_surf_t *s, bool focused)
{
    return th(mrb, s, focused ? A512_TH_SEL : A512_TH_TEXT);
}

#define BEGIN_SP(sp) a512_surf_t S; a512_surf_get(mrb, sp, &S); a512_surf_t *s = &S
#define END_SP() a512_surf_close(mrb, s); return mrb_nil_value()

/* ---- the parts, on a surface -------------------------------------------- */

static void w_panel(mrb_state *mrb, a512_surf_t *s, int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0) return;
    a512_fill_rect(mrb, s, x, y, w, h, th(mrb, s, A512_TH_BOX));
    a512_rect(mrb, s, x, y, w, h, th(mrb, s, A512_TH_BORDER));
}

static void w_titled_panel(mrb_state *mrb, a512_surf_t *s, int x, int y, int w, int h, mrb_value title)
{
    w_panel(mrb, s, x, y, w, h);
    a512_text_clip(mrb, s, x + 4, a512_vc(y, 15), SP(title), w - 8, th(mrb, s, A512_TH_EMPH));
    a512_line(mrb, s, x, y + 14, x + w - 1, y + 14, th(mrb, s, A512_TH_BORDER));
}

static void w_text_center(mrb_state *mrb, a512_surf_t *s, int y, mrb_value text, int c)
{
    a512_text(mrb, s, (W - tw(mrb, s, text)) / 2, y, SP(text), c);
}

static void w_button(mrb_state *mrb, a512_surf_t *s, int x, int y, int w, mrb_value label, bool focused)
{
    if (focused) a512_fill_rect(mrb, s, x, y, w, 15, th(mrb, s, A512_TH_BOX));
    a512_rect(mrb, s, x, y, w, 15, th(mrb, s, focused ? A512_TH_SEL : A512_TH_BORDER));
    a512_text(mrb, s, x + (w - tw(mrb, s, label)) / 2, a512_vc(y, 15), SP(label), focus_color(mrb, s, focused));
}

void a512_draw_scrollbar(mrb_state *mrb, a512_surf_t *s, int x, int y, int h, int top, int visible, int total)
{
    if (total <= visible || visible <= 0 || h < 3) return;
    top = clamp(top, 0, total - visible);
    int t = h * visible / total;
    if (t < 6) t = 6;
    if (t > h) t = h;
    int ty = y + h * top / total;
    if (ty + t > y + h) ty = y + h - t;
    a512_fill_rect(mrb, s, x, y, 3, h, th(mrb, s, A512_TH_BOX));
    a512_fill_rect(mrb, s, x, ty, 3, t, th(mrb, s, A512_TH_BORDER));
}

static void w_cell(mrb_state *mrb, a512_surf_t *s, int x, int y, int w, int h, mrb_value text, bool selected)
{
    int border = th(mrb, s, selected ? A512_TH_SEL : A512_TH_BORDER);
    int tc = th(mrb, s, selected ? A512_TH_SEL : A512_TH_TEXT);
    if (selected) a512_fill_rect(mrb, s, x, y, w, h, th(mrb, s, A512_TH_BOX));
    a512_rect(mrb, s, x, y, w, h, border);
    a512_text_clip(mrb, s, x + 3, a512_vc(y, h), SP(text), w - 6, tc);
}

/* ---- Widget: fixed colours, the theme, sizes ----------------------------- */

#define INT_METHOD(name, expr) \
    static mrb_value name(mrb_state *mrb, mrb_value self) { (void)mrb; (void)self; return mrb_fixnum_value(expr); }

INT_METHOD(w_bg, 0x000000)
INT_METHOD(w_amber, 0xF5972D)
INT_METHOD(w_dim, 0xCFA45F)
INT_METHOD(w_gold, 0xFFD966)
INT_METHOD(w_dark, 0x241604)
INT_METHOD(w_theme_background, a512_theme[A512_TH_BG])
INT_METHOD(w_theme_text, a512_theme[A512_TH_TEXT])
INT_METHOD(w_theme_emphasis, a512_theme[A512_TH_EMPH])
INT_METHOD(w_theme_border, a512_theme[A512_TH_BORDER])
INT_METHOD(w_theme_selected, a512_theme[A512_TH_SEL])
INT_METHOD(w_theme_box, a512_theme[A512_TH_BOX])
INT_METHOD(w_char_width, 6)
INT_METHOD(w_row_height, A512_ROW_H)
INT_METHOD(w_header_height, A512_HEADER_H)
INT_METHOD(w_body_top, A512_BODY_TOP)
INT_METHOD(w_body_bottom, A512_BODY_BOTTOM)
INT_METHOD(w_body_height, A512_BODY_H)

static mrb_value w_text_width(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, text;
    mrb_get_args(mrb, "oo", &sp, &text);
    a512_surf_t s;
    a512_surf_get(mrb, sp, &s);
    return mrb_fixnum_value(tw(mrb, &s, str_of(mrb, text)));
}

// Widget.clip(sp, text, width): cut to width px; ">" marks a cut.
static mrb_value w_clip(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, text;
    mrb_int width;
    mrb_get_args(mrb, "ooi", &sp, &text, &width);
    a512_surf_t s;
    a512_surf_get(mrb, sp, &s);
    text = str_of(mrb, text);
    bool mark = false;
    int n = a512_clip_len(mrb, s.font, SP(text), (int)width, &mark);
    mrb_value out = mrb_str_new(mrb, RSTRING_PTR(text), n);
    if (mark) mrb_str_cat_lit(mrb, out, ">");
    return out;
}

/* ---- bars (draw/bar.c) --------------------------------------------------- */

static mrb_value w_header(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, title, right = mrb_nil_value();
    mrb_get_args(mrb, "oo|o", &sp, &title, &right);
    title = str_of(mrb, title);
    right = mrb_nil_p(right) ? mrb_str_new_lit(mrb, "") : str_of(mrb, right);
    BEGIN_SP(sp);
    int ty = a512_vc(0, A512_HEADER_H);
    a512_rect(mrb, s, 0, 0, W - 1, A512_HEADER_H, th(mrb, s, A512_TH_BORDER));
    a512_text_clip(mrb, s, 5, ty, SP(title), W - 10, th(mrb, s, A512_TH_EMPH));
    if (RSTRING_LEN(right) > 0) {
        bool mark = false;
        int n = a512_clip_len(mrb, s->font, SP(right), W / 2, &mark);
        int rw = a512_text_width(mrb, s->font, RSTRING_PTR(right), n);
        if (mark) rw += a512_metrics(mrb, s->font)->half;
        a512_text_clip(mrb, s, W - 5 - rw, ty, SP(right), W / 2, th(mrb, s, A512_TH_TEXT));
    }
    END_SP();
}

static mrb_value w_footer(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, msg;
    mrb_get_args(mrb, "oo", &sp, &msg);
    msg = str_of(mrb, msg);
    BEGIN_SP(sp);
    int fy = H - A512_FOOTER_H;
    a512_line(mrb, s, 0, fy, W - 1, fy, th(mrb, s, A512_TH_BORDER));
    a512_text_clip(mrb, s, 3, fy + 1, SP(msg), W - 6, th(mrb, s, A512_TH_TEXT));
    END_SP();
}

static mrb_value w_hints(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, hints;
    mrb_get_args(mrb, "oA", &sp, &hints);
    BEGIN_SP(sp);
    int fy = H - A512_FOOTER_H;
    int ty = fy + 1;
    int x = 3;
    a512_line(mrb, s, 0, fy, W - 1, fy, th(mrb, s, A512_TH_BORDER));
    int n = (int)RARRAY_LEN(hints);
    if (n > 12) n = 12;
    for (int i = 0; i < n; i++) {
        mrb_value pair = RARRAY_PTR(hints)[i];
        if (!mrb_array_p(pair) || RARRAY_LEN(pair) < 2) {
            a512_raise(mrb, s, E_TYPE_ERROR, "expected Array");
        }
        mrb_value k = str_of(mrb, RARRAY_PTR(pair)[0]);
        mrb_value label = str_of(mrb, RARRAY_PTR(pair)[1]);
        mrb_value key = mrb_str_new_lit(mrb, "[");
        mrb_str_cat_str(mrb, key, k);
        mrb_str_cat_lit(mrb, key, "]");
        a512_text(mrb, s, x, ty, SP(key), th(mrb, s, A512_TH_EMPH));
        x += tw(mrb, s, key) + 6;
        a512_text(mrb, s, x, ty, SP(label), th(mrb, s, A512_TH_TEXT));
        x += tw(mrb, s, label) + 6;
    }
    END_SP();
}

static mrb_value w_separator(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp;
    mrb_int y;
    mrb_get_args(mrb, "oi", &sp, &y);
    BEGIN_SP(sp);
    a512_line(mrb, s, 0, (int)y, W - 1, (int)y, th(mrb, s, A512_TH_BORDER));
    END_SP();
}

static mrb_value w_vseparator(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp;
    mrb_int x, y, h;
    mrb_get_args(mrb, "oiii", &sp, &x, &y, &h);
    BEGIN_SP(sp);
    if (h > 0) a512_line(mrb, s, (int)x, (int)y, (int)x, (int)(y + h - 1), th(mrb, s, A512_TH_BORDER));
    END_SP();
}

static mrb_value w_tabs(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, labels;
    mrb_int y, active;
    mrb_get_args(mrb, "oiAi", &sp, &y, &labels, &active);
    BEGIN_SP(sp);
    int x = 0;
    int n = (int)RARRAY_LEN(labels);
    if (n > 12) n = 12;
    for (int i = 0; i < n; i++) {
        mrb_value label = str_of(mrb, RARRAY_PTR(labels)[i]);
        int w = tw(mrb, s, label) + 12;
        if (i == active) {
            a512_fill_rect(mrb, s, x, (int)y, w, 15, th(mrb, s, A512_TH_BOX));
            a512_rect(mrb, s, x, (int)y, w, 15, th(mrb, s, A512_TH_SEL));
        } else {
            a512_line(mrb, s, x, (int)y + 14, x + w - 1, (int)y + 14, th(mrb, s, A512_TH_BORDER));
        }
        a512_text(mrb, s, x + 6, a512_vc((int)y, 15), SP(label),
                  th(mrb, s, i == active ? A512_TH_SEL : A512_TH_TEXT));
        x += w;
    }
    if (x < W) a512_line(mrb, s, x, (int)y + 14, W - 1, (int)y + 14, th(mrb, s, A512_TH_BORDER));
    END_SP();
}

/* ---- panels (draw/panel.c) ----------------------------------------------- */

static mrb_value w_panel_m(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp;
    mrb_int x, y, w, h;
    mrb_get_args(mrb, "oiiii", &sp, &x, &y, &w, &h);
    BEGIN_SP(sp);
    w_panel(mrb, s, (int)x, (int)y, (int)w, (int)h);
    END_SP();
}

static mrb_value w_titled_panel_m(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, title;
    mrb_int x, y, w, h;
    mrb_get_args(mrb, "oiiiio", &sp, &x, &y, &w, &h, &title);
    title = str_of(mrb, title);
    BEGIN_SP(sp);
    w_titled_panel(mrb, s, (int)x, (int)y, (int)w, (int)h, title);
    END_SP();
}

static mrb_value w_toast(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, msg;
    mrb_get_args(mrb, "oo", &sp, &msg);
    msg = str_of(mrb, msg);
    BEGIN_SP(sp);
    int w = tw(mrb, s, msg) + 16;
    if (w > W - 16) w = W - 16;
    int x = (W - w) / 2;
    int y = H - 34;
    w_panel(mrb, s, x, y, w, 18);
    a512_text_clip(mrb, s, x + 8, a512_vc(y, 18), SP(msg), w - 16, th(mrb, s, A512_TH_EMPH));
    END_SP();
}

static mrb_value w_splash(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, title, sub = mrb_nil_value();
    mrb_get_args(mrb, "oo|o", &sp, &title, &sub);
    title = str_of(mrb, title);
    sub = mrb_nil_p(sub) ? mrb_str_new_lit(mrb, "") : str_of(mrb, sub);
    BEGIN_SP(sp);
    int cy = H / 2;
    a512_fill_rect(mrb, s, 0, 0, s->w, s->h, th(mrb, s, A512_TH_BG));
    a512_set_font_size(mrb, s, 24);
    w_text_center(mrb, s, cy - 18, title, th(mrb, s, A512_TH_EMPH));
    a512_set_font_size(mrb, s, 12);   // as AREA512: back to 12, not to what it was
    if (RSTRING_LEN(sub) > 0) w_text_center(mrb, s, cy + 12, sub, th(mrb, s, A512_TH_TEXT));
    END_SP();
}

/* ---- text (draw/text.c) -------------------------------------------------- */

static mrb_value w_text_center_m(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, text, c = mrb_nil_value();
    mrb_int y;
    mrb_get_args(mrb, "oio|o", &sp, &y, &text, &c);
    text = str_of(mrb, text);
    BEGIN_SP(sp);
    w_text_center(mrb, s, (int)y, text, color_or(mrb, s, c, A512_TH_TEXT));
    END_SP();
}

static mrb_value w_text_right(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, text, c = mrb_nil_value();
    mrb_int rx, y;
    mrb_get_args(mrb, "oiio|o", &sp, &rx, &y, &text, &c);
    text = str_of(mrb, text);
    BEGIN_SP(sp);
    a512_text(mrb, s, (int)rx - tw(mrb, s, text), (int)y, SP(text), color_or(mrb, s, c, A512_TH_TEXT));
    END_SP();
}

// [[text, colour?], ...] or plain strings, centred as a block.
static mrb_value w_center_lines(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, lines;
    mrb_get_args(mrb, "oA", &sp, &lines);
    BEGIN_SP(sp);
    int n = (int)RARRAY_LEN(lines);
    if (n > 12) n = 12;
    int y = (H - n * A512_ROW_H) / 2;
    for (int i = 0; i < n; i++) {
        mrb_value row = RARRAY_PTR(lines)[i];
        mrb_value t;
        int c;
        if (mrb_string_p(row)) {
            t = row;
            c = th(mrb, s, A512_TH_TEXT);
        } else if (mrb_array_p(row) && RARRAY_LEN(row) >= 1) {
            t = str_of(mrb, RARRAY_PTR(row)[0]);
            c = RARRAY_LEN(row) >= 2 ? a512_color(mrb, s, mrb_as_int(mrb, RARRAY_PTR(row)[1]))
                                     : th(mrb, s, A512_TH_TEXT);
        } else {
            t = str_of(mrb, row);
            c = th(mrb, s, A512_TH_TEXT);
        }
        w_text_center(mrb, s, a512_vc(y + i * A512_ROW_H, A512_ROW_H), t, c);
    }
    END_SP();
}

// Bytes of the first line of text from byte at that fit in width: break at
// the last space, or at the character that does not fit.
static int wrap_len(const char *t, int n, int at, int width, const a512_metrics_t *m)
{
    int off = at;
    int last_space = -1;
    int w = 0;
    while (off < n) {
        char b = t[off];
        if (b == '\n') break;
        if (b == ' ') last_space = off;
        w += a512_char_w(t, n, off, m);
        if (w > width) return (last_space > at ? last_space : off) - at;
        off = a512_next_char(t, n, off);
    }
    return off - at;
}

static mrb_value w_wrap_text(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, text, c = mrb_nil_value();
    mrb_int x, y, w, h;
    mrb_get_args(mrb, "oiiiio|o", &sp, &x, &y, &w, &h, &text, &c);
    text = str_of(mrb, text);
    a512_surf_t S;
    a512_surf_get(mrb, sp, &S);
    a512_surf_t *s = &S;
    int color = color_or(mrb, s, c, A512_TH_TEXT);
    const a512_metrics_t *m = a512_metrics(mrb, s->font);
    const char *t = RSTRING_PTR(text);
    int n = (int)RSTRING_LEN(text);
    int max = (int)h / A512_ROW_H;
    int line = 0;
    int at = 0;
    while (at < n && line < max) {
        int len = wrap_len(t, n, at, (int)w, m);
        if (len == 0 && t[at] != '\n') len = a512_next_char(t, n, at) - at;
        a512_text(mrb, s, (int)x, (int)y + line * A512_ROW_H, t + at, len, color);
        at += len;
        if (at < n && t[at] == '\n') {
            at++;
        } else {
            while (at < n && t[at] == ' ') at++;
        }
        line++;
    }
    a512_surf_close(mrb, s);
    return mrb_fixnum_value(line);
}

// Text scrolled left by offset px inside w; answers the text's width.
static mrb_value w_marquee(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, text;
    mrb_int x, y, w, offset;
    mrb_get_args(mrb, "oiiioi", &sp, &x, &y, &w, &text, &offset);
    text = str_of(mrb, text);
    a512_surf_t S;
    a512_surf_get(mrb, sp, &S);
    a512_surf_t *s = &S;
    const a512_metrics_t *m = a512_metrics(mrb, s->font);
    const char *t = RSTRING_PTR(text);
    int n = (int)RSTRING_LEN(text);
    if (offset < 0) offset = 0;
    int total = 0;
    for (int i = 0; i < n; i = a512_next_char(t, n, i)) total += a512_char_w(t, n, i, m);
    int start = 0;
    int start_w = 0;
    while (start < n) {
        int cw = a512_char_w(t, n, start, m);
        if (start_w + cw > offset) break;
        start_w += cw;
        start = a512_next_char(t, n, start);
    }
    int len = 0;
    int vw = 0;
    while (start + len < n) {
        int cw = a512_char_w(t, n, start + len, m);
        if (vw + cw > w) break;
        vw += cw;
        len = a512_next_char(t, n, start + len) - start;
    }
    a512_text(mrb, s, (int)x - ((int)offset - start_w), (int)y, t + start, len, th(mrb, s, A512_TH_TEXT));
    a512_surf_close(mrb, s);
    return mrb_fixnum_value(total);
}

static mrb_value w_big_text(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, text, c = mrb_nil_value();
    mrb_int x, y;
    mrb_get_args(mrb, "oiio|o", &sp, &x, &y, &text, &c);
    text = str_of(mrb, text);
    BEGIN_SP(sp);
    int color = color_or(mrb, s, c, A512_TH_EMPH);
    a512_set_font_size(mrb, s, 24);
    a512_text(mrb, s, (int)x, (int)y, SP(text), color);
    a512_set_font_size(mrb, s, 12);   // as AREA512: back to 12
    END_SP();
}

/* ---- tables (draw/table.c) ----------------------------------------------- */

static mrb_value w_cell_m(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, text, sel;
    mrb_int x, y, w, h;
    mrb_get_args(mrb, "oiiiioo", &sp, &x, &y, &w, &h, &text, &sel);
    text = str_of(mrb, text);
    BEGIN_SP(sp);
    w_cell(mrb, s, (int)x, (int)y, (int)w, (int)h, text, mrb_test(sel));
    END_SP();
}

static void w_table(mrb_state *mrb, mrb_value sp, int x, int y, mrb_value widths, mrb_value texts, bool sel)
{
    BEGIN_SP(sp);
    int n = (int)RARRAY_LEN(widths);
    if (RARRAY_LEN(texts) < n) n = (int)RARRAY_LEN(texts);
    if (n > 8) n = 8;
    for (int i = 0; i < n; i++) {
        int w = (int)mrb_as_int(mrb, RARRAY_PTR(widths)[i]);
        w_cell(mrb, s, x, y, w, A512_ROW_H, str_of(mrb, RARRAY_PTR(texts)[i]), sel);
        x += w;
    }
    a512_surf_close(mrb, s);
}

static mrb_value w_table_header(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, widths, labels;
    mrb_int x, y;
    mrb_get_args(mrb, "oiiAA", &sp, &x, &y, &widths, &labels);
    w_table(mrb, sp, (int)x, (int)y, widths, labels, false);
    return mrb_nil_value();
}

static mrb_value w_table_row(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, widths, texts, sel;
    mrb_int x, y;
    mrb_get_args(mrb, "oiiAAo", &sp, &x, &y, &widths, &texts, &sel);
    w_table(mrb, sp, (int)x, (int)y, widths, texts, mrb_test(sel));
    return mrb_nil_value();
}

static mrb_value w_field(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, label, value, focused;
    mrb_int x, y, w;
    mrb_get_args(mrb, "oiiiooo", &sp, &x, &y, &w, &label, &value, &focused);
    label = str_of(mrb, label);
    value = str_of(mrb, value);
    BEGIN_SP(sp);
    bool f = mrb_test(focused);
    int ty = a512_vc((int)y, 15);
    if (f) {
        a512_fill_rect(mrb, s, (int)x, (int)y, (int)w, 15, th(mrb, s, A512_TH_BOX));
        a512_rect(mrb, s, (int)x, (int)y, (int)w, 15, th(mrb, s, A512_TH_SEL));
    }
    a512_text(mrb, s, (int)x + 3, ty, SP(label), th(mrb, s, f ? A512_TH_SEL : A512_TH_TEXT));
    a512_text(mrb, s, (int)(x + w) - 3 - tw(mrb, s, value), ty, SP(value), th(mrb, s, A512_TH_EMPH));
    END_SP();
}

/* ---- indicators (draw/indicator.c) --------------------------------------- */

static mrb_value w_gauge(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp;
    mrb_int x, y, w, value, max;
    mrb_get_args(mrb, "oiiiii", &sp, &x, &y, &w, &value, &max);
    BEGIN_SP(sp);
    if (max > 0 && w >= 4) {
        int v = clamp((int)value, 0, (int)max);
        a512_rect(mrb, s, (int)x, (int)y, (int)w, 9, th(mrb, s, A512_TH_BORDER));
        a512_fill_rect(mrb, s, (int)x + 2, (int)y + 2, ((int)w - 4) * v / (int)max, 5, th(mrb, s, A512_TH_EMPH));
    }
    END_SP();
}

static mrb_value w_slider(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, focused;
    mrb_int x, y, w, value, max;
    mrb_get_args(mrb, "oiiiiio", &sp, &x, &y, &w, &value, &max, &focused);
    BEGIN_SP(sp);
    if (max > 0 && w >= 7) {
        int v = clamp((int)value, 0, (int)max);
        int kx = (int)x + ((int)w - 7) * v / (int)max;
        a512_line(mrb, s, (int)x, (int)y + 5, (int)(x + w) - 1, (int)y + 5, th(mrb, s, A512_TH_BORDER));
        a512_fill_rect(mrb, s, kx, (int)y, 7, 11, th(mrb, s, mrb_test(focused) ? A512_TH_SEL : A512_TH_BORDER));
    }
    END_SP();
}

static mrb_value w_scrollbar(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp;
    mrb_int x, y, h, top, visible, total;
    mrb_get_args(mrb, "oiiiiii", &sp, &x, &y, &h, &top, &visible, &total);
    BEGIN_SP(sp);
    a512_draw_scrollbar(mrb, s, (int)x, (int)y, (int)h, (int)top, (int)visible, (int)total);
    END_SP();
}

static mrb_value w_hscrollbar(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp;
    mrb_int x, y, w, left, visible, total;
    mrb_get_args(mrb, "oiiiiii", &sp, &x, &y, &w, &left, &visible, &total);
    BEGIN_SP(sp);
    if (total > visible && visible > 0 && w >= 3) {
        int l = clamp((int)left, 0, (int)(total - visible));
        int t = (int)(w * visible / total);
        if (t < 6) t = 6;
        if (t > w) t = (int)w;
        int tx = (int)x + (int)w * l / (int)total;
        if (tx + t > x + w) tx = (int)(x + w) - t;
        a512_fill_rect(mrb, s, (int)x, (int)y, (int)w, 3, th(mrb, s, A512_TH_BOX));
        a512_fill_rect(mrb, s, tx, (int)y, t, 3, th(mrb, s, A512_TH_BORDER));
    }
    END_SP();
}

static mrb_value w_badge(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, text;
    mrb_int x, y;
    mrb_get_args(mrb, "oiio", &sp, &x, &y, &text);
    text = str_of(mrb, text);
    BEGIN_SP(sp);
    int w = tw(mrb, s, text) + 8;
    a512_fill_rect(mrb, s, (int)x, (int)y, w, 13, th(mrb, s, A512_TH_BORDER));
    a512_text(mrb, s, (int)x + 4, a512_vc((int)y, 13), SP(text), th(mrb, s, A512_TH_BG));
    END_SP();
}

// The device's battery level; "?" where it has none (the sim).
static mrb_value w_battery(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp;
    mrb_int x, y;
    mrb_get_args(mrb, "oii", &sp, &x, &y);
    BEGIN_SP(sp);
    int pct = fmrb_bnd_app_battery_level();
    a512_rect(mrb, s, (int)x, (int)y, 18, 9, th(mrb, s, A512_TH_BORDER));
    a512_fill_rect(mrb, s, (int)x + 18, (int)y + 2, 2, 5, th(mrb, s, A512_TH_BORDER));
    if (pct < 0) {
        a512_text(mrb, s, (int)x + 5, a512_vc((int)y, 9), "?", 1, th(mrb, s, A512_TH_TEXT));
    } else {
        pct = clamp(pct, 0, 100);
        a512_fill_rect(mrb, s, (int)x + 2, (int)y + 2, 14 * pct / 100, 5, th(mrb, s, A512_TH_EMPH));
    }
    END_SP();
}

static mrb_value w_busy(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp;
    mrb_int x, y, frame;
    mrb_get_args(mrb, "oiii", &sp, &x, &y, &frame);
    BEGIN_SP(sp);
    static const char spin[] = "|/-\\";
    int i = (int)(((frame % 4) + 4) % 4);
    a512_text(mrb, s, (int)x, (int)y, spin + i, 1, th(mrb, s, A512_TH_EMPH));
    END_SP();
}

static mrb_value w_page_dots(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp;
    mrb_int y, count, active;
    mrb_get_args(mrb, "oiii", &sp, &y, &count, &active);
    BEGIN_SP(sp);
    if (count > 0) {
        int x = (W - ((int)count * 10 - 4)) / 2;
        for (int i = 0; i < count; i++) {
            if (i == active) {
                a512_fill_circle(mrb, s, x + i * 10, (int)y, 2, th(mrb, s, A512_TH_SEL));
            } else {
                a512_circle(mrb, s, x + i * 10, (int)y, 2, th(mrb, s, A512_TH_BORDER));
            }
        }
    }
    END_SP();
}

/* ---- charts (draw/chart.c) ----------------------------------------------- */

static int chart_values(mrb_state *mrb, mrb_value values, int *out, int max_n)
{
    int n = (int)RARRAY_LEN(values);
    if (n > max_n) n = max_n;
    for (int i = 0; i < n; i++) out[i] = (int)mrb_as_int(mrb, RARRAY_PTR(values)[i]);
    return n;
}

static int chart_max(mrb_state *mrb, mrb_value values, int max)
{
    if (max > 0) return max;
    int m = 0;
    for (mrb_int i = 0; i < RARRAY_LEN(values); i++) {
        int v = (int)mrb_as_int(mrb, RARRAY_PTR(values)[i]);
        if (v > m) m = v;
    }
    return m;
}

static int chart_y(int y, int h, int v, int max)
{
    if (v < 0) v = 0;
    if (v > max) v = max;
    return y + h - 1 - (h - 1) * v / max;
}

static mrb_value w_bar_chart(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, values;
    mrb_int x, y, w, h, max;
    mrb_get_args(mrb, "oiiiiAi", &sp, &x, &y, &w, &h, &values, &max);
    int v[64];
    int n = chart_values(mrb, values, v, 64);
    int mx = chart_max(mrb, values, (int)max);
    BEGIN_SP(sp);
    if (mx > 0 && n > 0 && w > 0 && h > 0) {
        a512_line(mrb, s, (int)x, (int)(y + h) - 1, (int)(x + w) - 1, (int)(y + h) - 1, th(mrb, s, A512_TH_BORDER));
        int slot = (int)w / n;
        int bw = slot - 2;
        if (bw < 2) bw = 2;
        for (int i = 0; i < n; i++) {
            int by = chart_y((int)y, (int)h, v[i], mx);
            a512_fill_rect(mrb, s, (int)x + i * slot, by, bw, (int)(y + h) - by, th(mrb, s, A512_TH_EMPH));
        }
    }
    END_SP();
}

static mrb_value w_line_chart(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, values;
    mrb_int x, y, w, h, max;
    mrb_get_args(mrb, "oiiiiAi", &sp, &x, &y, &w, &h, &values, &max);
    int v[64];
    int n = chart_values(mrb, values, v, 64);
    int mx = chart_max(mrb, values, (int)max);
    BEGIN_SP(sp);
    if (mx > 0 && n > 1 && w > 0 && h > 0) {
        int c = th(mrb, s, A512_TH_EMPH);
        a512_line(mrb, s, (int)x, (int)(y + h) - 1, (int)(x + w) - 1, (int)(y + h) - 1, th(mrb, s, A512_TH_BORDER));
        int px = (int)x;
        int py = chart_y((int)y, (int)h, v[0], mx);
        a512_fill_circle(mrb, s, px, py, 1, c);
        for (int i = 1; i < n; i++) {
            int qx = (int)x + i * ((int)w - 1) / (n - 1);
            int qy = chart_y((int)y, (int)h, v[i], mx);
            a512_line(mrb, s, px, py, qx, qy, c);
            a512_fill_circle(mrb, s, qx, qy, 1, c);
            px = qx;
            py = qy;
        }
    }
    END_SP();
}

/* ---- controls (draw/control.c) ------------------------------------------- */

static mrb_value w_button_m(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, label, focused;
    mrb_int x, y, w;
    mrb_get_args(mrb, "oiiioo", &sp, &x, &y, &w, &label, &focused);
    label = str_of(mrb, label);
    BEGIN_SP(sp);
    w_button(mrb, s, (int)x, (int)y, (int)w, label, mrb_test(focused));
    END_SP();
}

static mrb_value w_checkbox(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, label, checked, focused;
    mrb_int x, y;
    mrb_get_args(mrb, "oiiooo", &sp, &x, &y, &label, &checked, &focused);
    label = str_of(mrb, label);
    BEGIN_SP(sp);
    bool f = mrb_test(focused);
    a512_rect(mrb, s, (int)x, (int)y + 1, 9, 9, th(mrb, s, f ? A512_TH_SEL : A512_TH_BORDER));
    if (mrb_test(checked)) a512_fill_rect(mrb, s, (int)x + 2, (int)y + 3, 5, 5, th(mrb, s, A512_TH_SEL));
    a512_text(mrb, s, (int)x + 13, (int)y, SP(label), focus_color(mrb, s, f));
    END_SP();
}

static mrb_value w_radio(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, label, selected, focused;
    mrb_int x, y;
    mrb_get_args(mrb, "oiiooo", &sp, &x, &y, &label, &selected, &focused);
    label = str_of(mrb, label);
    BEGIN_SP(sp);
    bool f = mrb_test(focused);
    a512_circle(mrb, s, (int)x + 4, (int)y + 5, 4, th(mrb, s, f ? A512_TH_SEL : A512_TH_BORDER));
    if (mrb_test(selected)) a512_fill_circle(mrb, s, (int)x + 4, (int)y + 5, 2, th(mrb, s, A512_TH_SEL));
    a512_text(mrb, s, (int)x + 13, (int)y, SP(label), focus_color(mrb, s, f));
    END_SP();
}

static mrb_value w_toggle(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, on, focused;
    mrb_int x, y;
    mrb_get_args(mrb, "oiioo", &sp, &x, &y, &on, &focused);
    BEGIN_SP(sp);
    bool o = mrb_test(on);
    a512_rect(mrb, s, (int)x, (int)y, 24, 11, th(mrb, s, mrb_test(focused) ? A512_TH_SEL : A512_TH_BORDER));
    a512_fill_rect(mrb, s, (int)x + (o ? 13 : 2), (int)y + 2, 9, 7, th(mrb, s, o ? A512_TH_SEL : A512_TH_BORDER));
    END_SP();
}

static mrb_value w_spinner(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value sp, text, focused;
    mrb_int x, y, w;
    mrb_get_args(mrb, "oiiioo", &sp, &x, &y, &w, &text, &focused);
    text = str_of(mrb, text);
    BEGIN_SP(sp);
    bool f = mrb_test(focused);
    int ac = th(mrb, s, f ? A512_TH_SEL : A512_TH_BORDER);
    a512_text(mrb, s, (int)x, (int)y, "<", 1, ac);
    a512_text(mrb, s, (int)(x + w) - 6, (int)y, ">", 1, ac);
    a512_text(mrb, s, (int)x + ((int)w - tw(mrb, s, text)) / 2, (int)y, SP(text), focus_color(mrb, s, f));
    END_SP();
}

/* ---- modals (core/modal.c) ----------------------------------------------- */

enum { M_INPUT, M_NUMBER, M_CONFIRM, M_DIALOG, M_MENU, M_ALERT };
enum { R_NIL, R_INT, R_TRUE, R_FALSE, R_STR };

// The open modal. Its strings stay in Widget's @_modal ([label, items]),
// which keeps them for the collector between keys.
typedef struct {
    bool open;
    int kind;
    int measure_font;    // the font of the sprite it was given (widths)
    int screen_font;     // the font it draws in on the screen
    int screen_dx, screen_dy;
    bool own_screen;     // drawn through a screen of its own (not the sprite)
    int n, sel, vis, pw, ph, px, py, bw;
    int min, max;
    char input[INPUT_MAX];
    int input_len;
    int result_kind;
    int result;
} a512_modal_t;

FMRB_EXT_RAM_BSS_ATTR static a512_modal_t md;

void a512_widget_reset(void)
{
    memset(&md, 0, sizeof(md));
}

static mrb_value modal_args(mrb_state *mrb)
{
    struct RClass *w = mrb_class_get(mrb, "Widget");
    return mrb_iv_get(mrb, mrb_obj_value(w), mrb_intern_lit(mrb, "@_modal"));
}

static mrb_value modal_label(mrb_state *mrb)
{
    mrb_value a = modal_args(mrb);
    return mrb_array_p(a) ? RARRAY_PTR(a)[0] : mrb_str_new_lit(mrb, "");
}

static mrb_value modal_item(mrb_state *mrb, int i)
{
    mrb_value a = modal_args(mrb);
    mrb_value items = mrb_array_p(a) ? RARRAY_PTR(a)[1] : mrb_nil_value();
    if (!mrb_array_p(items) || i >= RARRAY_LEN(items)) return mrb_str_new_lit(mrb, "");
    return RARRAY_PTR(items)[i];
}

// The screen a modal draws on: the sprite when it is the screen's
// BandedSprite, else one of its own (AREA512 draws a modal only through the
// screen; here a modal given a plain Sprite is seen too).
static void modal_screen(mrb_state *mrb, a512_surf_t *s)
{
    a512_surf_screen(mrb, s, md.screen_font);
    if (!md.own_screen) {
        s->dx = md.screen_dx;
        s->dy = md.screen_dy;
    }
}

static int mw(mrb_state *mrb, mrb_value str)
{
    return a512_text_width(mrb, md.measure_font, SP(str));
}

static int panel_width(mrb_state *mrb, mrb_value title)
{
    int w = mw(mrb, title) + 24;
    for (int i = 0; i < md.n; i++) {
        int iw = mw(mrb, modal_item(mrb, i)) + 24;
        if (iw > w) w = iw;
    }
    return clamp(w, 96, W - 24);
}

// The input line: the label above, the text and a cursor below, its start
// dropped while it is too wide.
static void draw_input(mrb_state *mrb, mrb_value label, const char *input, int len)
{
    char vis[INPUT_MAX + 32];
    if (len > (int)sizeof(vis) - 2) len = (int)sizeof(vis) - 2;
    memcpy(vis, input, len);
    vis[len] = '_';
    int vl = len + 1;
    int a = 0;
    while (a < vl && a512_text_width(mrb, md.measure_font, vis + a, vl - a) > W - 8) {
        a = a512_next_char(vis, vl, a);
    }
    int y = H - 50;
    int ly = y + (36 - (A512_ROW_H + A512_FONT_H)) / 2;
    a512_surf_t S;
    modal_screen(mrb, &S);
    a512_surf_t *s = &S;
    a512_fill_rect(mrb, s, 0, 0, s->w, s->h, th(mrb, s, A512_TH_BG));
    w_panel(mrb, s, 0, y, W, 36);
    a512_text(mrb, s, 4, ly, SP(label), th(mrb, s, A512_TH_TEXT));
    a512_text(mrb, s, 4, ly + A512_ROW_H, vis + a, vl - a, th(mrb, s, A512_TH_EMPH));
    a512_present(mrb, s);
}

static void modal_draw(mrb_state *mrb)
{
    mrb_value label = modal_label(mrb);
    if (md.kind == M_INPUT || md.kind == M_NUMBER) {
        draw_input(mrb, label, md.input, md.input_len);
        return;
    }
    if (md.kind == M_CONFIRM) {
        static const char yn[] = "[y] Yes   [n] No";
        draw_input(mrb, label, yn, (int)sizeof(yn) - 1);
        return;
    }
    a512_surf_t S;
    modal_screen(mrb, &S);
    a512_surf_t *s = &S;
    a512_fill_rect(mrb, s, 0, 0, s->w, s->h, th(mrb, s, A512_TH_BG));
    if (md.kind == M_DIALOG) {
        w_titled_panel(mrb, s, md.px, md.py, md.pw, 44, label);
        for (int i = 0; i < md.n; i++) {
            w_button(mrb, s, md.px + 6 + i * md.bw, md.py + 22, md.bw - 2, modal_item(mrb, i), i == md.sel);
        }
    } else if (md.kind == M_MENU) {
        int top = md.sel - md.vis + 1;
        if (top < 0) top = 0;
        w_titled_panel(mrb, s, md.px, md.py, md.pw, md.ph, label);
        for (int r = 0; r < md.vis; r++) {
            int idx = top + r;
            int ry = md.py + 16 + r * A512_ROW_H;
            if (idx == md.sel) a512_fill_rect(mrb, s, md.px + 2, ry, md.pw - 4, A512_ROW_H, th(mrb, s, A512_TH_BOX));
            mrb_value item = modal_item(mrb, idx);
            a512_text(mrb, s, md.px + 8, a512_vc(ry, A512_ROW_H), SP(item),
                      th(mrb, s, idx == md.sel ? A512_TH_SEL : A512_TH_TEXT));
        }
        a512_draw_scrollbar(mrb, s, md.px + md.pw - 4, md.py + 16, md.vis * A512_ROW_H, top, md.vis, md.n);
    } else {
        int my = md.py + (44 - (A512_ROW_H + A512_FONT_H)) / 2;
        w_panel(mrb, s, md.px, md.py, md.pw, 44);
        w_text_center(mrb, s, my, label, th(mrb, s, A512_TH_EMPH));
        w_text_center(mrb, s, my + A512_ROW_H, mrb_str_new_lit(mrb, "Press any key"), th(mrb, s, A512_TH_TEXT));
    }
    a512_present(mrb, s);
}

static void modal_done(int kind, int value)
{
    md.open = false;
    md.result_kind = kind;
    md.result = value;
}

// Widget._modal_open(sp, kind, label, items_or_initial, a, b) -> true when
// the modal is up and wants keys; false when it is over already (its result
// is ready).
static mrb_value w_modal_open(mrb_state *mrb, mrb_value self)
{
    mrb_value sp, label, b;
    mrb_int kind, a, c;
    mrb_get_args(mrb, "oiooii", &sp, &kind, &label, &b, &a, &c);
    a512_surf_t sps;
    a512_surf_get(mrb, sp, &sps);
    label = str_of(mrb, label);
    memset(&md, 0, sizeof(md));
    md.kind = (int)kind;
    md.measure_font = sps.font;
    md.own_screen = sps.kind != A512_SURF_SCREEN;
    md.screen_font = md.own_screen ? 12 : sps.font;
    md.screen_dx = sps.dx;
    md.screen_dy = sps.dy;
    mrb_value items = mrb_nil_value();
    if (kind == M_DIALOG || kind == M_MENU) {
        if (!mrb_array_p(b)) mrb_raise(mrb, E_TYPE_ERROR, "expected Array");
        md.n = (int)RARRAY_LEN(b);
        if (md.n > MAX_ITEMS) md.n = MAX_ITEMS;
        items = mrb_ary_new_capa(mrb, md.n);
        for (int i = 0; i < md.n; i++) mrb_ary_push(mrb, items, str_of(mrb, RARRAY_PTR(b)[i]));
    }
    mrb_value keep = mrb_ary_new_capa(mrb, 2);
    mrb_ary_push(mrb, keep, label);
    mrb_ary_push(mrb, keep, items);
    mrb_iv_set(mrb, self, mrb_intern_lit(mrb, "@_modal"), keep);
    if (kind == M_INPUT || kind == M_NUMBER) {
        mrb_value init = str_of(mrb, b);
        int len = (int)RSTRING_LEN(init);
        const char *p = RSTRING_PTR(init);
        if (kind == M_INPUT && len > INPUT_MAX - 1) len = a512_prev_char(p, INPUT_MAX);
        if (len > INPUT_MAX - 1) len = INPUT_MAX - 1;
        memcpy(md.input, p, len);
        md.input_len = len;
        md.min = (int)a;
        md.max = (int)c;
    } else if (kind == M_DIALOG) {
        if (md.n <= 0) {
            modal_done(R_NIL, 0);
            return mrb_false_value();
        }
        md.pw = panel_width(mrb, label);
        md.px = (W - md.pw) / 2;
        md.py = (H - 44) / 2;
        md.bw = (md.pw - 12) / md.n;
    } else if (kind == M_MENU) {
        if (md.n <= 0) {
            modal_done(R_NIL, 0);
            return mrb_false_value();
        }
        md.sel = clamp((int)a, 0, md.n - 1);
        md.vis = (H - 34) / A512_ROW_H;
        if (md.vis > md.n) md.vis = md.n;
        md.pw = panel_width(mrb, label);
        md.ph = md.vis * A512_ROW_H + 18;
        md.px = (W - md.pw) / 2;
        md.py = (H - md.ph) / 2;
    } else if (kind == M_ALERT) {
        md.pw = clamp(mw(mrb, label) + 24, 96, W - 24);
        md.px = (W - md.pw) / 2;
        md.py = (H - 44) / 2;
    } else if (kind != M_CONFIRM) {
        mrb_raise(mrb, E_ARGUMENT_ERROR, "unknown modal");
    }
    md.open = true;
    modal_draw(mrb);
    return mrb_true_value();
}

static bool key_is(mrb_value k, const char *name)
{
    size_t n = strlen(name);
    return RSTRING_LEN(k) == (mrb_int)n && memcmp(RSTRING_PTR(k), name, n) == 0;
}

static int parse_int(const char *p, int n)
{
    int i = 0;
    bool neg = false;
    if (i < n && p[i] == '-') {
        neg = true;
        i++;
    }
    long v = 0;
    while (i < n && p[i] >= '0' && p[i] <= '9') {
        v = v * 10 + (p[i] - '0');
        if (v > 0x7FFFFFFF) v = 0x7FFFFFFF;
        i++;
    }
    return (int)(neg ? -v : v);
}

// Widget._modal_key(key) -> true while the modal stays up. key is what
// Widget.read_key gives.
static mrb_value w_modal_key(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value k;
    mrb_get_args(mrb, "S", &k);
    if (!md.open) return mrb_false_value();
    bool esc = key_is(k, "ESC");
    bool enter = key_is(k, "ENTER");
    switch (md.kind) {
    case M_INPUT:
    case M_NUMBER:
        if (key_is(k, "UP") || key_is(k, "DOWN") || key_is(k, "LEFT") || key_is(k, "RIGHT")) {
            return mrb_true_value();
        }
        if (esc) {
            modal_done(R_NIL, 0);
            return mrb_false_value();
        }
        if (enter) {
            if (md.kind == M_INPUT) {
                modal_done(R_STR, 0);
            } else {
                modal_done(R_INT, clamp(parse_int(md.input, md.input_len), md.min, md.max));
            }
            return mrb_false_value();
        }
        if (key_is(k, "BS")) {
            if (md.input_len > 0) md.input_len = a512_prev_char(md.input, md.input_len);
        } else if (RSTRING_LEN(k) == 1) {
            uint8_t b = (uint8_t)RSTRING_PTR(k)[0];
            bool ok = b >= 0x20 && b <= 0x7E;
            if (md.kind == M_NUMBER && !((b >= '0' && b <= '9') || (b == '-' && md.input_len == 0))) ok = false;
            if (ok && md.input_len < INPUT_MAX - 1) md.input[md.input_len++] = (char)b;
        }
        break;
    case M_CONFIRM:
        if (esc) {
            modal_done(R_FALSE, 0);
            return mrb_false_value();
        }
        if (key_is(k, "y") || key_is(k, "Y")) {
            modal_done(R_TRUE, 0);
            return mrb_false_value();
        }
        if (key_is(k, "n") || key_is(k, "N")) {
            modal_done(R_FALSE, 0);
            return mrb_false_value();
        }
        break;
    case M_DIALOG:
        if (esc) {
            modal_done(R_NIL, 0);
            return mrb_false_value();
        }
        if (enter) {
            modal_done(R_INT, md.sel);
            return mrb_false_value();
        }
        if (key_is(k, "LEFT")) md.sel = clamp(md.sel - 1, 0, md.n - 1);
        if (key_is(k, "RIGHT")) md.sel = clamp(md.sel + 1, 0, md.n - 1);
        break;
    case M_MENU:
        if (esc) {
            modal_done(R_NIL, 0);
            return mrb_false_value();
        }
        if (enter) {
            modal_done(R_INT, md.sel);
            return mrb_false_value();
        }
        if (key_is(k, "UP") || key_is(k, "k") || key_is(k, ";")) md.sel = clamp(md.sel - 1, 0, md.n - 1);
        if (key_is(k, "DOWN") || key_is(k, "j") || key_is(k, ".")) md.sel = clamp(md.sel + 1, 0, md.n - 1);
        break;
    default:
        modal_done(R_NIL, 0);
        return mrb_false_value();
    }
    modal_draw(mrb);
    return mrb_true_value();
}

// Widget._modal_result: what the modal that ended gives back.
static mrb_value w_modal_result(mrb_state *mrb, mrb_value self)
{
    mrb_iv_set(mrb, self, mrb_intern_lit(mrb, "@_modal"), mrb_nil_value());
    switch (md.result_kind) {
    case R_INT: return mrb_fixnum_value(md.result);
    case R_TRUE: return mrb_true_value();
    case R_FALSE: return mrb_false_value();
    case R_STR: return mrb_str_new(mrb, md.input, md.input_len);
    default: return mrb_nil_value();
    }
}

/* ---- the class ----------------------------------------------------------- */

void a512_widget_define(mrb_state *mrb)
{
    struct RClass *c = mrb_define_class(mrb, "Widget", mrb->object_class);
    mrb_define_const(mrb, c, "WIDTH", mrb_fixnum_value(W));
    mrb_define_const(mrb, c, "HEIGHT", mrb_fixnum_value(H));
    mrb_define_const(mrb, c, "FONT_H", mrb_fixnum_value(A512_FONT_H));
    mrb_define_const(mrb, c, "ROW_H", mrb_fixnum_value(A512_ROW_H));
    mrb_define_const(mrb, c, "HEADER_H", mrb_fixnum_value(A512_HEADER_H));
    mrb_define_const(mrb, c, "FOOTER_H", mrb_fixnum_value(A512_FOOTER_H));

    static const struct {
        const char *name;
        mrb_func_t f;
        mrb_aspec a;
    } m[] = {
        {"bg", w_bg, MRB_ARGS_NONE()},
        {"amber", w_amber, MRB_ARGS_NONE()},
        {"dim", w_dim, MRB_ARGS_NONE()},
        {"gold", w_gold, MRB_ARGS_NONE()},
        {"dark", w_dark, MRB_ARGS_NONE()},
        {"theme_background", w_theme_background, MRB_ARGS_NONE()},
        {"theme_text", w_theme_text, MRB_ARGS_NONE()},
        {"theme_emphasis", w_theme_emphasis, MRB_ARGS_NONE()},
        {"theme_border", w_theme_border, MRB_ARGS_NONE()},
        {"theme_selected", w_theme_selected, MRB_ARGS_NONE()},
        {"theme_box", w_theme_box, MRB_ARGS_NONE()},
        {"char_width", w_char_width, MRB_ARGS_NONE()},
        {"row_height", w_row_height, MRB_ARGS_NONE()},
        {"header_height", w_header_height, MRB_ARGS_NONE()},
        {"body_top", w_body_top, MRB_ARGS_NONE()},
        {"body_bottom", w_body_bottom, MRB_ARGS_NONE()},
        {"body_height", w_body_height, MRB_ARGS_NONE()},
        {"text_width", w_text_width, MRB_ARGS_REQ(2)},
        {"clip", w_clip, MRB_ARGS_REQ(3)},
        {"header", w_header, MRB_ARGS_ARG(2, 1)},
        {"footer", w_footer, MRB_ARGS_REQ(2)},
        {"hints", w_hints, MRB_ARGS_REQ(2)},
        {"separator", w_separator, MRB_ARGS_REQ(2)},
        {"vseparator", w_vseparator, MRB_ARGS_REQ(4)},
        {"tabs", w_tabs, MRB_ARGS_REQ(4)},
        {"battery", w_battery, MRB_ARGS_REQ(3)},
        {"splash", w_splash, MRB_ARGS_ARG(2, 1)},
        {"big_text", w_big_text, MRB_ARGS_ARG(4, 1)},
        {"toast", w_toast, MRB_ARGS_REQ(2)},
        {"panel", w_panel_m, MRB_ARGS_REQ(5)},
        {"titled_panel", w_titled_panel_m, MRB_ARGS_REQ(6)},
        {"text_center", w_text_center_m, MRB_ARGS_ARG(3, 1)},
        {"text_right", w_text_right, MRB_ARGS_ARG(4, 1)},
        {"center_lines", w_center_lines, MRB_ARGS_REQ(2)},
        {"wrap_text", w_wrap_text, MRB_ARGS_ARG(6, 1)},
        {"marquee", w_marquee, MRB_ARGS_REQ(6)},
        {"cell", w_cell_m, MRB_ARGS_REQ(7)},
        {"table_header", w_table_header, MRB_ARGS_REQ(5)},
        {"table_row", w_table_row, MRB_ARGS_REQ(6)},
        {"field", w_field, MRB_ARGS_REQ(7)},
        {"gauge", w_gauge, MRB_ARGS_REQ(6)},
        {"slider", w_slider, MRB_ARGS_REQ(7)},
        {"scrollbar", w_scrollbar, MRB_ARGS_REQ(7)},
        {"hscrollbar", w_hscrollbar, MRB_ARGS_REQ(7)},
        {"badge", w_badge, MRB_ARGS_REQ(4)},
        {"busy", w_busy, MRB_ARGS_REQ(4)},
        {"page_dots", w_page_dots, MRB_ARGS_REQ(4)},
        {"bar_chart", w_bar_chart, MRB_ARGS_REQ(7)},
        {"line_chart", w_line_chart, MRB_ARGS_REQ(7)},
        {"button", w_button_m, MRB_ARGS_REQ(6)},
        {"checkbox", w_checkbox, MRB_ARGS_REQ(6)},
        {"radio", w_radio, MRB_ARGS_REQ(6)},
        {"toggle", w_toggle, MRB_ARGS_REQ(5)},
        {"spinner", w_spinner, MRB_ARGS_REQ(6)},
        {"_modal_open", w_modal_open, MRB_ARGS_REQ(6)},
        {"_modal_key", w_modal_key, MRB_ARGS_REQ(1)},
        {"_modal_result", w_modal_result, MRB_ARGS_NONE()},
    };
    for (size_t i = 0; i < sizeof(m) / sizeof(m[0]); i++) {
        mrb_define_class_method(mrb, c, m[i].name, m[i].f, m[i].a);
    }
}
