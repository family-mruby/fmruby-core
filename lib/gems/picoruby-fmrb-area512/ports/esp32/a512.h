/*
 * picoruby-fmrb-area512: AREA512's Widget, WidgetList, WidgetTextView and Dot
 * in C, for the AREA512 layer of the App Store (family-mruby-apps,
 * apps/area512_runner), which keeps the rest of AREA512's API in Ruby.
 *
 * Written from the C of AREA512 (https://github.com/engneer-hamachan/area512,
 * MIT License, Copyright (c) 2026 hamachang): picoruby-area512-widget and
 * picoruby-area512-dot. See the LICENSE file of this gem.
 *
 * Nothing is defined in a VM until the layer calls FmrbApp._area512_native:
 * the other apps carry one method. The C side keeps one set of state (the
 * theme, the window it draws on, an open modal, the dot editor), so one
 * AREA512 app at a time: a second VM that asks while the first one is alive
 * gets an error that says so.
 *
 * Drawing goes through the app boundary (fmrb_gen/fmrb_boundary.h) on the
 * drawer of the app's window. A sprite of the layer (BandedSprite, Sprite,
 * QuaternarySprite, Ruby objects) is read from its instance variables: @img
 * (a sprite image of the graphics side, or none for the screen), @dx/@dy
 * (where its (0, 0) is in the window), @width, @height, @_font_size and @pal
 * (a QuaternarySprite's palette).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <mruby.h>

#define A512_SCREEN_W 240
#define A512_SCREEN_H 135
#define A512_FONT_H 13
#define A512_ROW_H 16
#define A512_HEADER_H 17
#define A512_FOOTER_H 14
#define A512_BODY_TOP (A512_HEADER_H + 3)
#define A512_BODY_BOTTOM (A512_SCREEN_H - 16)
#define A512_BODY_H (A512_BODY_BOTTOM - A512_BODY_TOP + 1)

enum { A512_TH_BG, A512_TH_TEXT, A512_TH_EMPH, A512_TH_BORDER, A512_TH_SEL, A512_TH_BOX, A512_TH_N };

enum { A512_SURF_NONE, A512_SURF_SCREEN, A512_SURF_IMAGE };

// A sprite of the layer, read for one call.
typedef struct {
    mrb_value obj;
    int kind;           // A512_SURF_*
    int32_t drawer;
    int img;            // sprite image id (A512_SURF_IMAGE)
    int dx, dy;         // where (0, 0) is in the window (A512_SURF_SCREEN)
    int w, h;
    int font;           // efont size: 10, 12, 14, 16 or 24
    mrb_value pal;      // a QuaternarySprite's palette (RGB888 Array) or nil
    bool open;          // the drawer is aimed at the image
    int face;           // the face set on the image in this call (0: none)
} a512_surf_t;

// Glyph widths of an efont size as drawn here: ASCII, wide, half-width kana.
typedef struct {
    uint8_t half, wide, kana;
} a512_metrics_t;

typedef struct {
    mrb_sym img, dx, dy, width, height, font_size, pal, app, ox, oy, gfx, running;
} a512_syms_t;

extern a512_syms_t a512_sym;
extern uint32_t a512_theme[A512_TH_N];
extern struct RClass *a512_banded_class;

/* a512_core.c */
void a512_surf_get(mrb_state *mrb, mrb_value sp, a512_surf_t *s);
void a512_surf_screen(mrb_state *mrb, a512_surf_t *s, int font);
void a512_surf_close(mrb_state *mrb, a512_surf_t *s);
void a512_set_font_size(mrb_state *mrb, a512_surf_t *s, int font);
mrb_noreturn void a512_raise(mrb_state *mrb, a512_surf_t *s, struct RClass *c, const char *msg);
int a512_color(mrb_state *mrb, a512_surf_t *s, mrb_int rgb);
int a512_rgb332(mrb_int rgb);
void a512_line(mrb_state *mrb, a512_surf_t *s, int x0, int y0, int x1, int y1, int c);
void a512_rect(mrb_state *mrb, a512_surf_t *s, int x, int y, int w, int h, int c);
void a512_fill_rect(mrb_state *mrb, a512_surf_t *s, int x, int y, int w, int h, int c);
void a512_circle(mrb_state *mrb, a512_surf_t *s, int x, int y, int r, int c);
void a512_fill_circle(mrb_state *mrb, a512_surf_t *s, int x, int y, int r, int c);
void a512_text(mrb_state *mrb, a512_surf_t *s, int x, int y, const char *str, int len, int c);
void a512_present(mrb_state *mrb, a512_surf_t *s);
const a512_metrics_t *a512_metrics(mrb_state *mrb, int font);
int a512_text_width(mrb_state *mrb, int font, const char *str, int len);
int a512_char_w(const char *str, int len, int i, const a512_metrics_t *m);
int a512_next_char(const char *str, int len, int i);
int a512_prev_char(const char *str, int i);
int a512_clip_len(mrb_state *mrb, int font, const char *str, int len, int width, bool *mark);
void a512_text_clip(mrb_state *mrb, a512_surf_t *s, int x, int y, const char *str, int len, int width, int c);
const char *a512_root(void);

/* a512_widget.c */
void a512_widget_define(mrb_state *mrb);
void a512_widget_reset(void);
void a512_draw_scrollbar(mrb_state *mrb, a512_surf_t *s, int x, int y, int h, int top, int visible, int total);
int a512_vc(int y, int h);

/* a512_list.c */
void a512_list_define(mrb_state *mrb);

/* a512_dot.c */
void a512_dot_define(mrb_state *mrb);
void a512_dot_reset(void);
