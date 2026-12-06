/*
 * picoruby-fmrb-area512: the gem's state, the sprites of the layer as drawing
 * targets, text measuring and the Area512 / Area512::Draw methods.
 *
 * Written from the C of AREA512 (https://github.com/engneer-hamachan/area512,
 * MIT License, Copyright (c) 2026 hamachang), picoruby-area512-widget
 * (core/metrics.c) and area512_hal's sprite functions, and from the Ruby
 * layer this replaces (family-mruby-apps apps/area512_runner). See a512.h.
 */
#include <string.h>
#include <stdio.h>

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/string.h>
#include <mruby/variable.h>

#include "a512.h"
#include "fmrb_app.h"
#include "fmrb_attr.h"
#include "fmrb_hal_file.h"
#include "fmrb_gen/fmrb_boundary.h"
#include "picoruby_fmrb_app.h"

#define A512_API_VERSION 1
#define A512_ROOT "/home/area512"

// One AREA512 app at a time (a512.h): who has the gem now, and what it
// draws on. Kept out of internal RAM.
typedef struct {
    mrb_state *owner;
    int32_t owner_id;
    uint32_t owner_gen;
    char owner_name[32];
    int32_t drawer;          // the window's drawer, or -1 while detached
    int canvas_face;         // the face last set on the window (0: unknown)
    uint8_t face_fam[5];     // per efont size index: the face drawn
    uint8_t face_size[5];
    uint8_t face_scale[5];   // and its text size (24: 12 drawn twice as big)
} a512_state_t;

FMRB_EXT_RAM_BSS_ATTR static a512_state_t st;
FMRB_EXT_RAM_BSS_ATTR a512_syms_t a512_sym;
FMRB_EXT_RAM_BSS_ATTR uint32_t a512_theme[A512_TH_N];
FMRB_EXT_RAM_BSS_ATTR struct RClass *a512_banded_class;

static const uint32_t theme_default[A512_TH_N] = {
    0x000000, 0xCFA45F, 0xEC5E00, 0xF5972D, 0xFFD966, 0x241604
};
static const char *const theme_keys[A512_TH_N] = {
    "background", "text", "emphasis", "border", "selected", "box"
};

const char *a512_root(void)
{
    return A512_ROOT;
}

/* ---- efont sizes and the faces they are drawn in ----------------------- */

static int font_index(int size)
{
    switch (size) {
    case 10: return 0;
    case 12: return 1;
    case 14: return 2;
    case 16: return 3;
    case 24: return 4;
    default: return -1;
    }
}

static int font_index_or_raise(mrb_state *mrb, a512_surf_t *s, mrb_int size)
{
    int i = font_index((int)size);
    if (i < 0) {
        a512_raise(mrb, s, E_ARGUMENT_ERROR, "font size must be 10, 12, 14, 16, or 24");
    }
    return i;
}

// efont 10/12/14/16/24 -> :ja 10/12/12/16 and 12 at text size 2, the
// nearest this machine carries (FmrbGfx.resolve_font). 14 and 24 are not
// carried whole (their full glyph sets are too big for the font areas).
// Asked once per VM that takes the gem.
static void resolve_faces(mrb_state *mrb)
{
    static const uint8_t asked[5] = {10, 12, 12, 16, 12};
    static const uint8_t scale[5] = {1, 1, 1, 1, 2};
    struct RClass *gfx = mrb_class_get(mrb, "FmrbGfx");
    for (int i = 0; i < 5; i++) {
        mrb_value key = mrb_ary_new_capa(mrb, 2);
        mrb_ary_push(mrb, key, mrb_symbol_value(mrb_intern_lit(mrb, "ja")));
        mrb_ary_push(mrb, key, mrb_fixnum_value(asked[i]));
        mrb_value got = mrb_funcall(mrb, mrb_obj_value(gfx), "resolve_font", 1, key);
        uint8_t fam = FMRB_BND_GFX_SET_FONT_RAW_FAMILY_DEFAULT;
        uint8_t size = 12;
        if (mrb_array_p(got) && RARRAY_LEN(got) >= 1) {
            mrb_value f = RARRAY_PTR(got)[0];
            if (mrb_symbol_p(f) && mrb_symbol(f) == mrb_intern_lit(mrb, "ja")) {
                fam = FMRB_BND_GFX_SET_FONT_RAW_FAMILY_JA;
            } else if (mrb_symbol_p(f) && mrb_symbol(f) == mrb_intern_lit(mrb, "ja_bold")) {
                fam = FMRB_BND_GFX_SET_FONT_RAW_FAMILY_JA_BOLD;
            }
            if (RARRAY_LEN(got) >= 2 && mrb_integer_p(RARRAY_PTR(got)[1])) {
                size = (uint8_t)mrb_integer(RARRAY_PTR(got)[1]);
            }
        }
        st.face_fam[i] = fam;
        st.face_size[i] = size;
        st.face_scale[i] = scale[i];
    }
}

static int face_code(int i)
{
    return ((int)st.face_fam[i] << 8 | st.face_size[i]) + 1;
}

// The numbers FmrbGfx::FONT_METRICS has for the faces (and FmrbGfx#text_width
// adds up: the default face draws a wide character in misaki 8).
const a512_metrics_t *a512_metrics(mrb_state *mrb, int font)
{
    static const a512_metrics_t m_default = {6, 8, 4};
    static const a512_metrics_t m8 = {4, 8, 4};
    static const a512_metrics_t m10 = {5, 10, 10};
    static const a512_metrics_t m12 = {6, 12, 12};
    static const a512_metrics_t m16 = {8, 16, 16};
    static const a512_metrics_t m12x2 = {12, 24, 24};
    int i = font_index(font);
    if (i < 0) {
        a512_raise(mrb, NULL, E_ARGUMENT_ERROR, "font size must be 10, 12, 14, 16, or 24");
    }
    if (st.face_fam[i] == FMRB_BND_GFX_SET_FONT_RAW_FAMILY_DEFAULT) return &m_default;
    switch (st.face_size[i]) {
    case 8: return &m8;
    case 10: return &m10;
    case 16: return &m16;
    default: return st.face_scale[i] == 2 ? &m12x2 : &m12;
    }
}

int a512_next_char(const char *str, int len, int i)
{
    if (i >= len) return len;
    i++;
    while (i < len && ((uint8_t)str[i] & 0xC0) == 0x80) i++;
    return i;
}

int a512_prev_char(const char *str, int i)
{
    if (i <= 0) return 0;
    i--;
    while (i > 0 && ((uint8_t)str[i] & 0xC0) == 0x80) i--;
    return i;
}

int a512_char_w(const char *str, int len, int i, const a512_metrics_t *m)
{
    uint8_t b = (uint8_t)str[i];
    if (b < 0x80) return m->half;
    if (b < 0xC0) return 0;
    if (b == 0xEF) {
        uint8_t b1 = i + 1 < len ? (uint8_t)str[i + 1] : 0;
        uint8_t b2 = i + 2 < len ? (uint8_t)str[i + 2] : 0;
        if ((b1 == 0xBD && b2 >= 0xA1) || (b1 == 0xBE && b2 <= 0x9F)) return m->kana;
    }
    return m->wide;
}

int a512_text_width(mrb_state *mrb, int font, const char *str, int len)
{
    const a512_metrics_t *m = a512_metrics(mrb, font);
    int w = 0;
    for (int i = 0; i < len; i = a512_next_char(str, len, i)) {
        w += a512_char_w(str, len, i, m);
    }
    return w;
}

// Bytes of str that fit in width px, AREA512's clip: when it does not fit
// whole, the cut leaves room for a ">" (*mark).
int a512_clip_len(mrb_state *mrb, int font, const char *str, int len, int width, bool *mark)
{
    const a512_metrics_t *m = a512_metrics(mrb, font);
    int total = 0;
    for (int i = 0; i < len; i = a512_next_char(str, len, i)) {
        total += a512_char_w(str, len, i, m);
    }
    *mark = false;
    if (total <= width) return len;
    int n = len;
    while (n > 0) {
        int j = a512_prev_char(str, n);
        total -= a512_char_w(str, len, j, m);
        n = j;
        if (total + m->half <= width) {
            *mark = true;
            return n;
        }
    }
    return 0;
}

/* ---- the window and the owner ------------------------------------------ */

static struct RClass *area512_module(mrb_state *mrb)
{
    return mrb_module_get(mrb, "Area512");
}

static struct RClass *quit_class(mrb_state *mrb)
{
    struct RClass *m = area512_module(mrb);
    if (mrb_const_defined(mrb, mrb_obj_value(m), mrb_intern_lit(mrb, "Quit"))) {
        return mrb_class_get_under(mrb, m, "Quit");
    }
    return E_RUNTIME_ERROR;
}

// Raise, with the drawer aimed back at the window first.
mrb_noreturn void a512_raise(mrb_state *mrb, a512_surf_t *s, struct RClass *c, const char *msg)
{
    if (s) a512_surf_close(mrb, s);
    mrb_raise(mrb, c, msg);
}

// The window's drawer, or Area512::Quit when the window has gone (the
// game's own loop unwinds on it).
static int32_t window_drawer(mrb_state *mrb)
{
    mrb_value app = mrb_iv_get(mrb, mrb_obj_value(area512_module(mrb)), a512_sym.app);
    if (st.drawer < 0 || mrb_nil_p(app) || !mrb_test(mrb_iv_get(mrb, app, a512_sym.running))) {
        mrb_raise(mrb, quit_class(mrb), "window closed");
    }
    return st.drawer;
}

static mrb_value window_gfx(mrb_state *mrb)
{
    mrb_value app = mrb_iv_get(mrb, mrb_obj_value(area512_module(mrb)), a512_sym.app);
    return mrb_nil_p(app) ? app : mrb_iv_get(mrb, app, a512_sym.gfx);
}

static mrb_int iv_int(mrb_state *mrb, mrb_value obj, mrb_sym name, mrb_int dflt)
{
    mrb_value v = mrb_iv_get(mrb, obj, name);
    return mrb_integer_p(v) ? mrb_integer(v) : dflt;
}

/* ---- sprites as targets ------------------------------------------------ */

void a512_surf_get(mrb_state *mrb, mrb_value sp, a512_surf_t *s)
{
    memset(s, 0, sizeof(*s));
    s->obj = sp;
    s->pal = mrb_nil_value();
    if (mrb_type(sp) != MRB_TT_OBJECT) {
        mrb_raise(mrb, E_TYPE_ERROR, "expected Sprite");
    }
    mrb_value w = mrb_iv_get(mrb, sp, a512_sym.width);
    if (!mrb_integer_p(w)) {
        mrb_raise(mrb, E_TYPE_ERROR, "expected Sprite");
    }
    s->w = (int)mrb_integer(w);
    s->h = (int)iv_int(mrb, sp, a512_sym.height, 0);
    s->font = (int)iv_int(mrb, sp, a512_sym.font_size, 12);
    s->dx = (int)iv_int(mrb, sp, a512_sym.dx, 0);
    s->dy = (int)iv_int(mrb, sp, a512_sym.dy, 0);
    s->drawer = window_drawer(mrb);
    if (mrb_obj_is_kind_of(mrb, sp, a512_banded_class)) {
        s->kind = A512_SURF_SCREEN;
        return;
    }
    mrb_value img = mrb_iv_get(mrb, sp, a512_sym.img);
    s->kind = mrb_integer_p(img) ? A512_SURF_IMAGE : A512_SURF_NONE;
    s->img = mrb_integer_p(img) ? (int)mrb_integer(img) : 0;
    s->pal = mrb_iv_get(mrb, sp, a512_sym.pal);
}

// The window itself, as a BandedSprite of font size font would be.
void a512_surf_screen(mrb_state *mrb, a512_surf_t *s, int font)
{
    memset(s, 0, sizeof(*s));
    s->obj = mrb_nil_value();
    s->pal = mrb_nil_value();
    s->kind = A512_SURF_SCREEN;
    s->drawer = window_drawer(mrb);
    struct RClass *m = area512_module(mrb);
    s->dx = (int)iv_int(mrb, mrb_obj_value(m), a512_sym.ox, 0);
    s->dy = (int)iv_int(mrb, mrb_obj_value(m), a512_sym.oy, 0);
    s->w = A512_SCREEN_W;
    s->h = A512_SCREEN_H;
    s->font = font;
}

// The sprite's text size, as the layer's sp._font_size = n.
void a512_set_font_size(mrb_state *mrb, a512_surf_t *s, int font)
{
    s->font = font;
    if (!mrb_nil_p(s->obj)) {
        mrb_iv_set(mrb, s->obj, a512_sym.font_size, mrb_fixnum_value(font));
    }
}

static bool surf_begin(mrb_state *mrb, a512_surf_t *s)
{
    if (s->kind == A512_SURF_NONE) return false;
    if (s->kind == A512_SURF_IMAGE && !s->open) {
        fmrb_bnd_gfx_set_sprite_image_target(s->drawer, s->img);
        s->open = true;
    }
    (void)mrb;
    return true;
}

void a512_surf_close(mrb_state *mrb, a512_surf_t *s)
{
    (void)mrb;
    if (s->open) {
        fmrb_bnd_gfx_set_sprite_image_target(s->drawer, 0);
        s->open = false;
        s->face = 0;
    }
}

int a512_rgb332(mrb_int rgb)
{
    int c = fmrb_bnd_gfx_rgb_to_332((int32_t)((rgb >> 16) & 0xFF), (int32_t)((rgb >> 8) & 0xFF),
                                    (int32_t)(rgb & 0xFF));
    // 0x01 is the colour key drawn see-through: pushed to black.
    return c == 1 ? 0 : c;
}

// RGB888 -> RGB332; on a QuaternarySprite the colour is a palette index.
int a512_color(mrb_state *mrb, a512_surf_t *s, mrb_int rgb)
{
    if (mrb_array_p(s->pal)) {
        if (rgb < 0 || rgb >= RARRAY_LEN(s->pal) || rgb >= 6) {
            a512_raise(mrb, s, E_ARGUMENT_ERROR, "expected a QuaternarySprite color index constant");
        }
        mrb_value v = RARRAY_PTR(s->pal)[rgb];
        return a512_rgb332(mrb_integer_p(v) ? mrb_integer(v) : 0);
    }
    return a512_rgb332(rgb);
}

void a512_line(mrb_state *mrb, a512_surf_t *s, int x0, int y0, int x1, int y1, int c)
{
    if (!surf_begin(mrb, s)) return;
    fmrb_bnd_gfx_draw_line(s->drawer, x0 + s->dx, y0 + s->dy, x1 + s->dx, y1 + s->dy, c);
}

void a512_rect(mrb_state *mrb, a512_surf_t *s, int x, int y, int w, int h, int c)
{
    if (!surf_begin(mrb, s)) return;
    fmrb_bnd_gfx_draw_rect(s->drawer, x + s->dx, y + s->dy, w, h, c);
}

void a512_fill_rect(mrb_state *mrb, a512_surf_t *s, int x, int y, int w, int h, int c)
{
    if (!surf_begin(mrb, s)) return;
    fmrb_bnd_gfx_fill_rect(s->drawer, x + s->dx, y + s->dy, w, h, c);
}

void a512_circle(mrb_state *mrb, a512_surf_t *s, int x, int y, int r, int c)
{
    if (!surf_begin(mrb, s)) return;
    fmrb_bnd_gfx_draw_circle(s->drawer, x + s->dx, y + s->dy, r, c);
}

void a512_fill_circle(mrb_state *mrb, a512_surf_t *s, int x, int y, int r, int c)
{
    if (!surf_begin(mrb, s)) return;
    fmrb_bnd_gfx_fill_circle(s->drawer, x + s->dx, y + s->dy, r, c);
}

static const char *fam_name(int fam)
{
    if (fam == FMRB_BND_GFX_SET_FONT_RAW_FAMILY_JA) return "ja";
    if (fam == FMRB_BND_GFX_SET_FONT_RAW_FAMILY_JA_BOLD) return "ja_bold";
    return "default";
}

// The face for the surface's efont size: the image has a face of its own;
// the window's is set through FmrbGfx#set_font (which the app's frame puts
// back), and only when it changed.
static void surf_face(mrb_state *mrb, a512_surf_t *s)
{
    int i = font_index_or_raise(mrb, s, s->font);
    int code = face_code(i);
    int size = st.face_fam[i] == FMRB_BND_GFX_SET_FONT_RAW_FAMILY_DEFAULT ? 12 : st.face_size[i];
    if (s->kind == A512_SURF_IMAGE) {
        if (s->face != code) {
            fmrb_bnd_gfx_set_font_raw(s->drawer, st.face_fam[i], size);
            s->face = code;
        }
        return;
    }
    if (st.canvas_face == code) return;
    mrb_value gfx = window_gfx(mrb);
    mrb_value fam = mrb_symbol_value(mrb_intern_cstr(mrb, fam_name(st.face_fam[i])));
    mrb_funcall(mrb, gfx, "set_font", 2, fam, mrb_fixnum_value(size));
    st.canvas_face = code;
}

// The text size around one draw_text of a scaled face (24). The window's goes
// through FmrbGfx#set_text_size, which the app's frame saves and puts back;
// an image's straight to the drawer while it is aimed at the image.
static void surf_scale(mrb_state *mrb, a512_surf_t *s, int scale)
{
    if (s->kind == A512_SURF_IMAGE) {
        fmrb_bnd_gfx_set_text_size_raw(s->drawer, scale);
        return;
    }
    mrb_funcall(mrb, window_gfx(mrb), "set_text_size", 1, mrb_fixnum_value(scale));
}

// Text cut to the sprite's columns in whole characters (the canvas would
// wrap a line that runs past its edge, where AREA512 cuts it).
void a512_text(mrb_state *mrb, a512_surf_t *s, int x, int y, const char *str, int len, int c)
{
    if (s->kind == A512_SURF_NONE) return;
    if (x < 0 || x + a512_text_width(mrb, s->font, str, len) > s->w) {
        const a512_metrics_t *m = a512_metrics(mrb, s->font);
        int a = 0;
        while (a < len && x < 0) {
            x += a512_char_w(str, len, a, m);
            a = a512_next_char(str, len, a);
        }
        int e = a;
        int w = x;
        while (e < len) {
            int cw = a512_char_w(str, len, e, m);
            if (w + cw > s->w) break;
            w += cw;
            e = a512_next_char(str, len, e);
        }
        if (e <= a) return;
        str += a;
        len = e - a;
    }
    surf_begin(mrb, s);
    surf_face(mrb, s);
    int scale = st.face_scale[font_index(s->font)];
    if (scale != 1) surf_scale(mrb, s, scale);
    fmrb_bnd_gfx_draw_text_raw(s->drawer, x + s->dx, y + s->dy, str, len, c, -1, 0);
    if (scale != 1) surf_scale(mrb, s, 1);
}

// Text clipped to width px with AREA512's ">" mark.
void a512_text_clip(mrb_state *mrb, a512_surf_t *s, int x, int y, const char *str, int len, int width,
                    int c)
{
    bool mark = false;
    int n = a512_clip_len(mrb, s->font, str, len, width, &mark);
    if (!mark) {
        a512_text(mrb, s, x, y, str, n, c);
        return;
    }
    char buf[96];
    if (n + 2 <= (int)sizeof(buf)) {
        memcpy(buf, str, n);
        buf[n] = '>';
        a512_text(mrb, s, x, y, buf, n + 1, c);
        return;
    }
    mrb_value t = mrb_str_new(mrb, str, n);
    mrb_str_cat_lit(mrb, t, ">");
    a512_text(mrb, s, x, y, RSTRING_PTR(t), (int)RSTRING_LEN(t), c);
}

void a512_present(mrb_state *mrb, a512_surf_t *s)
{
    (void)mrb;
    fmrb_bnd_gfx_present_raw(s->drawer, 0, 0, 0);
}

/* ---- the theme ---------------------------------------------------------- */

static uint32_t parse_hex(const char *p, int n)
{
    uint32_t v = 0;
    for (int i = 0; i < n; i++) {
        char c = p[i];
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else break;
        v = (v << 4) | (uint32_t)d;
    }
    return v & 0xFFFFFF;
}

static bool is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v';
}

// /etc/theme on the card (here /home/area512/etc/theme): one key=0xRRGGBB a
// line; AREA512's defaults for what is not there.
static void load_theme(mrb_state *mrb)
{
    memcpy(a512_theme, theme_default, sizeof(a512_theme));
    fmrb_file_t f = NULL;
    if (fmrb_hal_file_open(A512_ROOT "/etc/theme", FMRB_O_RDONLY, &f) != FMRB_OK) return;
    uint32_t size = 0;
    if (fmrb_hal_file_size(f, &size) != FMRB_OK || size == 0 || size > 4096) {
        fmrb_hal_file_close(f);
        return;
    }
    char *buf = (char *)mrb_malloc(mrb, size);
    size_t got = 0;
    fmrb_err_t r = fmrb_hal_file_read(f, buf, size, &got);
    fmrb_hal_file_close(f);
    if (r != FMRB_OK) got = 0;
    int i = 0;
    int n = (int)got;
    while (i < n) {
        int e = i;
        while (e < n && buf[e] != '\n') e++;
        int a = i;
        int b = e;
        i = e + 1;
        while (a < b && is_space(buf[a])) a++;
        while (b > a && is_space(buf[b - 1])) b--;
        int eq = a;
        while (eq < b && buf[eq] != '=') eq++;
        if (eq >= b) continue;
        int ka = a, kb = eq;
        while (kb > ka && is_space(buf[kb - 1])) kb--;
        int va = eq + 1;
        while (va < b && is_space(buf[va])) va++;
        if (b - va < 2 || buf[va] != '0' || (buf[va + 1] != 'x' && buf[va + 1] != 'X')) continue;
        for (int k = 0; k < A512_TH_N; k++) {
            int kl = (int)strlen(theme_keys[k]);
            if (kb - ka == kl && memcmp(buf + ka, theme_keys[k], kl) == 0) {
                a512_theme[k] = parse_hex(buf + va + 2, b - va - 2);
            }
        }
    }
    mrb_free(mrb, buf);
}

/* ---- Area512 ------------------------------------------------------------ */

// Area512._attach(app, ox, oy): the window the layer draws on (nil: none).
static mrb_value m_attach(mrb_state *mrb, mrb_value self)
{
    mrb_value app;
    mrb_int ox, oy;
    mrb_get_args(mrb, "oii", &app, &ox, &oy);
    mrb_iv_set(mrb, self, a512_sym.app, app);
    mrb_iv_set(mrb, self, a512_sym.ox, mrb_fixnum_value(ox));
    mrb_iv_set(mrb, self, a512_sym.oy, mrb_fixnum_value(oy));
    st.drawer = -1;
    st.canvas_face = 0;
    if (!mrb_nil_p(app)) {
        st.drawer = fmrb_gfx_drawer_of(mrb, mrb_iv_get(mrb, app, a512_sym.gfx));
    }
    return mrb_nil_value();
}

// Area512.color(rgb): RGB888 -> RGB332.
static mrb_value m_color(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_int rgb;
    mrb_get_args(mrb, "i", &rgb);
    return mrb_fixnum_value(a512_rgb332(rgb));
}

// Area512.font_key(size): the face an efont size is drawn in, [family, size].
static mrb_value m_font_key(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_int size;
    mrb_get_args(mrb, "i", &size);
    int i = font_index_or_raise(mrb, NULL, size);
    mrb_value key = mrb_ary_new_capa(mrb, 2);
    mrb_ary_push(mrb, key, mrb_symbol_value(mrb_intern_cstr(mrb, fam_name(st.face_fam[i]))));
    if (st.face_fam[i] != FMRB_BND_GFX_SET_FONT_RAW_FAMILY_DEFAULT) {
        mrb_ary_push(mrb, key, mrb_fixnum_value(st.face_size[i]));
    }
    return key;
}

// Area512.font(size): set the window's face for an efont size; nil: ask for
// it again next time (the frame and other drawing may change it between).
static mrb_value m_font(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value size;
    mrb_get_args(mrb, "o", &size);
    if (mrb_nil_p(size)) {
        st.canvas_face = 0;
        return mrb_nil_value();
    }
    a512_surf_t s;
    a512_surf_screen(mrb, &s, (int)mrb_as_int(mrb, size));
    surf_face(mrb, &s);
    return mrb_nil_value();
}

/* ---- Area512::Draw (the drawing methods of the layer's sprites) -------- */

static mrb_value d_width(mrb_state *mrb, mrb_value self)
{
    return mrb_iv_get(mrb, self, a512_sym.width);
}

static mrb_value d_height(mrb_state *mrb, mrb_value self)
{
    return mrb_iv_get(mrb, self, a512_sym.height);
}

static mrb_value d_font_size(mrb_state *mrb, mrb_value self)
{
    return mrb_iv_get(mrb, self, a512_sym.font_size);
}

static mrb_value d_set_font_size(mrb_state *mrb, mrb_value self)
{
    mrb_value v;
    mrb_get_args(mrb, "o", &v);
    mrb_iv_set(mrb, self, a512_sym.font_size, v);
    return v;
}

// Every primitive: the sprite, its colour (a deleted sprite draws nothing
// and takes any colour, as there), then the shape.
static bool draw_prep(mrb_state *mrb, mrb_value self, a512_surf_t *s, mrb_int color, int *c)
{
    a512_surf_get(mrb, self, s);
    if (s->kind == A512_SURF_NONE) return false;
    *c = a512_color(mrb, s, color);
    return true;
}

static mrb_value d_fill(mrb_state *mrb, mrb_value self)
{
    mrb_int color;
    mrb_get_args(mrb, "i", &color);
    a512_surf_t s;
    int c;
    if (draw_prep(mrb, self, &s, color, &c)) {
        a512_fill_rect(mrb, &s, 0, 0, s.w, s.h, c);
        a512_surf_close(mrb, &s);
    }
    return self;
}

static mrb_value d_pixel(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y, color;
    mrb_get_args(mrb, "iii", &x, &y, &color);
    a512_surf_t s;
    int c;
    if (draw_prep(mrb, self, &s, color, &c)) {
        a512_fill_rect(mrb, &s, (int)x, (int)y, 1, 1, c);
        a512_surf_close(mrb, &s);
    }
    return self;
}

static mrb_value d_line(mrb_state *mrb, mrb_value self)
{
    mrb_int x0, y0, x1, y1, color;
    mrb_get_args(mrb, "iiiii", &x0, &y0, &x1, &y1, &color);
    a512_surf_t s;
    int c;
    if (draw_prep(mrb, self, &s, color, &c)) {
        a512_line(mrb, &s, (int)x0, (int)y0, (int)x1, (int)y1, c);
        a512_surf_close(mrb, &s);
    }
    return self;
}

static mrb_value d_rect(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y, w, h, color;
    mrb_get_args(mrb, "iiiii", &x, &y, &w, &h, &color);
    a512_surf_t s;
    int c;
    if (draw_prep(mrb, self, &s, color, &c)) {
        a512_rect(mrb, &s, (int)x, (int)y, (int)w, (int)h, c);
        a512_surf_close(mrb, &s);
    }
    return self;
}

static mrb_value d_fill_rect(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y, w, h, color;
    mrb_get_args(mrb, "iiiii", &x, &y, &w, &h, &color);
    a512_surf_t s;
    int c;
    if (draw_prep(mrb, self, &s, color, &c)) {
        a512_fill_rect(mrb, &s, (int)x, (int)y, (int)w, (int)h, c);
        a512_surf_close(mrb, &s);
    }
    return self;
}

static mrb_value d_circle(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y, r, color;
    mrb_get_args(mrb, "iiii", &x, &y, &r, &color);
    a512_surf_t s;
    int c;
    if (draw_prep(mrb, self, &s, color, &c)) {
        a512_circle(mrb, &s, (int)x, (int)y, (int)r, c);
        a512_surf_close(mrb, &s);
    }
    return self;
}

static mrb_value d_fill_circle(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y, r, color;
    mrb_get_args(mrb, "iiii", &x, &y, &r, &color);
    a512_surf_t s;
    int c;
    if (draw_prep(mrb, self, &s, color, &c)) {
        a512_fill_circle(mrb, &s, (int)x, (int)y, (int)r, c);
        a512_surf_close(mrb, &s);
    }
    return self;
}

static mrb_value d_text(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y, color;
    mrb_value str;
    mrb_get_args(mrb, "iioi", &x, &y, &str, &color);
    str = mrb_obj_as_string(mrb, str);
    a512_surf_t s;
    int c;
    if (draw_prep(mrb, self, &s, color, &c)) {
        a512_text(mrb, &s, (int)x, (int)y, RSTRING_PTR(str), (int)RSTRING_LEN(str), c);
        a512_surf_close(mrb, &s);
    }
    return self;
}

/* ---- FmrbApp._area512_native: the gem, for one VM at a time ------------ */

static bool owner_alive(void)
{
    if (!st.owner) return false;
    if (st.owner_id < 0) return true;
    fmrb_app_task_context_t *c = fmrb_app_get_context_by_id(st.owner_id);
    return c && c->gen == st.owner_gen && c->vm_type == FMRB_VM_TYPE_MRUBY && c->mrb == st.owner;
}

static void define_all(mrb_state *mrb)
{
    a512_sym.img = mrb_intern_lit(mrb, "@img");
    a512_sym.dx = mrb_intern_lit(mrb, "@dx");
    a512_sym.dy = mrb_intern_lit(mrb, "@dy");
    a512_sym.width = mrb_intern_lit(mrb, "@width");
    a512_sym.height = mrb_intern_lit(mrb, "@height");
    a512_sym.font_size = mrb_intern_lit(mrb, "@_font_size");
    a512_sym.pal = mrb_intern_lit(mrb, "@pal");
    a512_sym.app = mrb_intern_lit(mrb, "@app");
    a512_sym.ox = mrb_intern_lit(mrb, "@ox");
    a512_sym.oy = mrb_intern_lit(mrb, "@oy");
    a512_sym.gfx = mrb_intern_lit(mrb, "@gfx");
    a512_sym.running = mrb_intern_lit(mrb, "@_running");

    struct RClass *m = mrb_define_module(mrb, "Area512");
    mrb_define_module_function(mrb, m, "_attach", m_attach, MRB_ARGS_REQ(3));
    mrb_define_module_function(mrb, m, "color", m_color, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, m, "font_key", m_font_key, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, m, "font", m_font, MRB_ARGS_REQ(1));
    mrb_iv_set(mrb, mrb_obj_value(m), a512_sym.app, mrb_nil_value());
    mrb_iv_set(mrb, mrb_obj_value(m), a512_sym.ox, mrb_fixnum_value(0));
    mrb_iv_set(mrb, mrb_obj_value(m), a512_sym.oy, mrb_fixnum_value(0));

    struct RClass *d = mrb_define_module_under(mrb, m, "Draw");
    mrb_define_method(mrb, d, "width", d_width, MRB_ARGS_NONE());
    mrb_define_method(mrb, d, "height", d_height, MRB_ARGS_NONE());
    mrb_define_method(mrb, d, "_font_size", d_font_size, MRB_ARGS_NONE());
    mrb_define_method(mrb, d, "_font_size=", d_set_font_size, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, d, "fill", d_fill, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, d, "pixel", d_pixel, MRB_ARGS_REQ(3));
    mrb_define_method(mrb, d, "line", d_line, MRB_ARGS_REQ(5));
    mrb_define_method(mrb, d, "rect", d_rect, MRB_ARGS_REQ(5));
    mrb_define_method(mrb, d, "fill_rect", d_fill_rect, MRB_ARGS_REQ(5));
    mrb_define_method(mrb, d, "circle", d_circle, MRB_ARGS_REQ(4));
    mrb_define_method(mrb, d, "fill_circle", d_fill_circle, MRB_ARGS_REQ(4));
    mrb_define_method(mrb, d, "text", d_text, MRB_ARGS_REQ(4));

    // The screen sprite; the layer gives it the rest (draw, region_top ...).
    a512_banded_class = mrb_define_class(mrb, "BandedSprite", mrb->object_class);
    mrb_include_module(mrb, a512_banded_class, d);

    a512_widget_define(mrb);
    a512_list_define(mrb);
    a512_dot_define(mrb);
}

// FmrbApp._area512_native -> the gem's version. Defines AREA512's classes in
// this VM and takes the gem for it; RuntimeError while another app has it.
static mrb_value app_area512_native(mrb_state *mrb, mrb_value self)
{
    (void)self;
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (st.owner != mrb) {
        if (owner_alive()) {
            char msg[96];
            snprintf(msg, sizeof(msg), "AREA512 apps run one at a time: close %s first", st.owner_name);
            mrb_raise(mrb, E_RUNTIME_ERROR, msg);
        }
        memset(&st, 0, sizeof(st));
        st.owner = mrb;
        st.owner_id = ctx ? (int32_t)ctx->app_id : -1;
        st.owner_gen = ctx ? ctx->gen : 0;
        snprintf(st.owner_name, sizeof(st.owner_name), "%s", ctx ? ctx->app_name : "another app");
        st.drawer = -1;
        a512_widget_reset();
        a512_dot_reset();
        define_all(mrb);
        resolve_faces(mrb);
        load_theme(mrb);
    }
    return mrb_fixnum_value(A512_API_VERSION);
}

void mrb_fmrb_area512_init(mrb_state *mrb)
{
    struct RClass *app = mrb_define_class(mrb, "FmrbApp", mrb->object_class);
    mrb_define_class_method(mrb, app, "_area512_native", app_area512_native, MRB_ARGS_NONE());
}

void mrb_fmrb_area512_final(mrb_state *mrb)
{
    if (st.owner == mrb) {
        memset(&st, 0, sizeof(st));
        st.drawer = -1;
        a512_widget_reset();
        a512_dot_reset();
    }
}
