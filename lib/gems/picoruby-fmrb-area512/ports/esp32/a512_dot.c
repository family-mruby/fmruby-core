/*
 * picoruby-fmrb-area512: Dot, AREA512's .a5d dot images, and their editor.
 *
 * Written from the C of AREA512 (https://github.com/engneer-hamachan/area512,
 * MIT License, Copyright (c) 2026 hamachang): picoruby-area512-dot's
 * area512_dot.c, core/dot_image.c, core/dot_editor.c and core/dot_draw.c,
 * with the same file format, checks, error messages, keys and screen. See
 * a512.h.
 *
 * .a5d: "A5DI", version 1, width, height, palette count (1..16); the palette
 * as RGB565 little endian; the pixels, two 4-bit indices a byte (left one in
 * the high nibble), width / 2 bytes a row; then the hitbox bits,
 * (width + 7) / 8 bytes a row, leftmost dot in the top bit (a file without
 * them reads as no hitbox). Index 0 is transparent. Paths are on the card,
 * rooted at /home/area512 as SD's.
 *
 * The editor waits for keys, which a C function cannot (see a512_widget.c):
 * it is kept here, one at a time, and the layer's Dot.edit hands it the keys
 * (Dot._edit_open, Dot._edit_key). After the first frame it draws only the
 * cells and parts that changed (AREA512 draws the whole screen each key;
 * 1024 cells are too many commands to send each time).
 */
#include <string.h>
#include <stdio.h>

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/data.h>
#include <mruby/string.h>
#include <mruby/variable.h>

#include "a512.h"
#include "fmrb_attr.h"
#include "fmrb_hal_file.h"

#define DOT_PATH_MAX 160

static const uint16_t default_palette[16] = {
    0x0000, 0xFFFF, 0xFAA8, 0xFE66, 0x3FE0, 0x367F, 0xC61F, 0xFB3F,
    0x0000, 0x8410, 0xFC40, 0x0400, 0x0010, 0x8010, 0x8A22, 0xC618
};

typedef struct {
    int w, h, n;
    uint16_t pal[16];
    uint32_t rgb[16];
    uint8_t *bytes;     // pixels (pb) then hitbox bits (hrow * h)
    int pb, hrow;
    int pl, pt, pr, pbm;
    int hit[4];
} a512_dot_t;

static void dot_free(mrb_state *mrb, void *p)
{
    a512_dot_t *d = (a512_dot_t *)p;
    if (!d) return;
    mrb_free(mrb, d->bytes);
    mrb_free(mrb, d);
}

static const struct mrb_data_type dot_type = {"Dot", dot_free};

static a512_dot_t *dot_of(mrb_state *mrb, mrb_value v)
{
    return (a512_dot_t *)mrb_data_get_ptr(mrb, v, &dot_type);
}

static uint32_t rgb565_to_888(uint16_t v)
{
    uint32_t r = ((v >> 11) & 0x1F) * 255;
    uint32_t g = ((v >> 5) & 0x3F) * 255;
    uint32_t b = (v & 0x1F) * 255;
    return (((r + 15) / 31) << 16) | (((g + 31) / 63) << 8) | ((b + 15) / 31);
}

static int dot_index(const a512_dot_t *d, int x, int y)
{
    if (x < 0 || x >= d->w || y < 0 || y >= d->h || !d->bytes) return 0;
    uint8_t b = d->bytes[y * (d->w / 2) + x / 2];
    return x % 2 == 0 ? (b >> 4) & 0x0F : b & 0x0F;
}

static void dot_set_index(a512_dot_t *d, int x, int y, int c)
{
    if (x < 0 || x >= d->w || y < 0 || y >= d->h || !d->bytes) return;
    uint8_t *b = &d->bytes[y * (d->w / 2) + x / 2];
    *b = x % 2 == 0 ? (uint8_t)((*b & 0x0F) | ((c & 0x0F) << 4)) : (uint8_t)((*b & 0xF0) | (c & 0x0F));
}

static bool dot_hit(const a512_dot_t *d, int x, int y)
{
    if (x < 0 || x >= d->w || y < 0 || y >= d->h || !d->bytes) return false;
    return ((d->bytes[d->pb + y * d->hrow + x / 8] >> (7 - x % 8)) & 1) == 1;
}

static void dot_set_hit(a512_dot_t *d, int x, int y, bool on)
{
    if (x < 0 || x >= d->w || y < 0 || y >= d->h || !d->bytes) return;
    uint8_t *b = &d->bytes[d->pb + y * d->hrow + x / 8];
    uint8_t m = (uint8_t)(1 << (7 - x % 8));
    *b = on ? (uint8_t)(*b | m) : (uint8_t)(*b & ~m);
}

// painted_* and the hitbox's bounds, as the file is read.
static void dot_bounds(a512_dot_t *d)
{
    int pl = d->w, pt = d->h, pr = -1, pbm = -1;
    int hl = d->w, ht = d->h, hr = -1, hbm = -1;
    for (int y = 0; y < d->h; y++) {
        for (int x = 0; x < d->w; x++) {
            if (dot_index(d, x, y) != 0) {
                if (x < pl) pl = x;
                if (x > pr) pr = x;
                if (y < pt) pt = y;
                if (y > pbm) pbm = y;
            }
            if (dot_hit(d, x, y)) {
                if (x < hl) hl = x;
                if (x > hr) hr = x;
                if (y < ht) ht = y;
                if (y > hbm) hbm = y;
            }
        }
    }
    if (pr < 0) {
        pl = 0;
        pt = 0;
    }
    if (hr < 0) {
        hl = 0;
        ht = 0;
    }
    d->pl = pl;
    d->pt = pt;
    d->pr = pr;
    d->pbm = pbm;
    d->hit[0] = hl;
    d->hit[1] = ht;
    d->hit[2] = hr;
    d->hit[3] = hbm;
}

// A path on the card: "/x/y.a5d" -> /home/area512/x/y.a5d; ".." is refused.
static void dot_path(mrb_state *mrb, mrb_value path, char *out)
{
    path = mrb_string_p(path) ? path : mrb_obj_as_string(mrb, path);
    const char *p = RSTRING_PTR(path);
    int n = (int)RSTRING_LEN(path);
    while (n > 0 && *p == '/') {
        p++;
        n--;
    }
    for (int i = 0; i + 1 < n; i++) {
        if (p[i] == '.' && p[i + 1] == '.') mrb_raise(mrb, E_RUNTIME_ERROR, "cannot open dot image");
    }
    if (n == 0) {
        snprintf(out, DOT_PATH_MAX, "%s", a512_root());
    } else {
        snprintf(out, DOT_PATH_MAX, "%s/%.*s", a512_root(), n, p);
    }
}

static mrb_value dot_new(mrb_state *mrb, struct RClass *c, a512_dot_t **out)
{
    a512_dot_t *d = (a512_dot_t *)mrb_malloc(mrb, sizeof(a512_dot_t));
    memset(d, 0, sizeof(*d));
    *out = d;
    return mrb_obj_value(mrb_data_object_alloc(mrb, c, d, &dot_type));
}

static void dot_setup(a512_dot_t *d)
{
    d->pb = (d->w / 2) * d->h;
    d->hrow = (d->w + 7) / 8;
    for (int i = 0; i < d->n; i++) d->rgb[i] = rgb565_to_888(d->pal[i]);
    dot_bounds(d);
}

// The file's bytes into a String, or the reason it cannot be a dot image.
static mrb_value dot_read(mrb_state *mrb, const char *path)
{
    fmrb_file_t f = NULL;
    if (fmrb_hal_file_open(path, FMRB_O_RDONLY, &f) != FMRB_OK) {
        mrb_raise(mrb, E_RUNTIME_ERROR, "cannot open dot image");
    }
    uint32_t size = 0;
    if (fmrb_hal_file_size(f, &size) != FMRB_OK) size = 0;
    if (size == 0) {
        fmrb_hal_file_close(f);
        mrb_raise(mrb, E_RUNTIME_ERROR, "empty dot image");
    }
    if (size > 64 * 1024) size = 64 * 1024;
    mrb_value buf = mrb_str_new(mrb, NULL, size);
    size_t got = 0;
    fmrb_err_t r = fmrb_hal_file_read(f, RSTRING_PTR(buf), size, &got);
    fmrb_hal_file_close(f);
    if (r != FMRB_OK) mrb_raise(mrb, E_RUNTIME_ERROR, "cannot open dot image");
    RSTR_SET_LEN(mrb_str_ptr(buf), got);
    return buf;
}

static mrb_value dot_load(mrb_state *mrb, struct RClass *c, mrb_value path, bool empty_is_blank)
{
    char p[DOT_PATH_MAX];
    dot_path(mrb, path, p);
    a512_dot_t *d;
    mrb_value obj;
    if (empty_is_blank) {
        fmrb_file_info_t info;
        if (fmrb_hal_file_stat(p, &info) == FMRB_OK && info.size == 0) {
            obj = dot_new(mrb, c, &d);
            d->w = 32;
            d->h = 32;
            d->n = 16;
            memcpy(d->pal, default_palette, sizeof(d->pal));
            int total = (32 / 2) * 32 + (32 + 7) / 8 * 32;
            d->bytes = (uint8_t *)mrb_malloc(mrb, total);
            memset(d->bytes, 0, total);
            dot_setup(d);
            return obj;
        }
    }
    mrb_value data = dot_read(mrb, p);
    const uint8_t *b = (const uint8_t *)RSTRING_PTR(data);
    int n = (int)RSTRING_LEN(data);
    if (n < 8 || memcmp(b, "A5DI", 4) != 0) mrb_raise(mrb, E_RUNTIME_ERROR, "not a dot image");
    if (b[4] != 1) mrb_raise(mrb, E_RUNTIME_ERROR, "unsupported dot image version");
    int w = b[5], h = b[6], pc = b[7];
    if (pc < 1 || pc > 16) mrb_raise(mrb, E_RUNTIME_ERROR, "invalid palette color count");
    int pb = (w / 2) * h;
    int hb = (w + 7) / 8 * h;
    if (pb <= 0) mrb_raise(mrb, E_RUNTIME_ERROR, "dot image is truncated");
    int at = 8 + pc * 2;
    if (at > n || at + pb > n) mrb_raise(mrb, E_RUNTIME_ERROR, "dot image is truncated");
    obj = dot_new(mrb, c, &d);
    d->w = w;
    d->h = h;
    d->n = pc;
    for (int i = 0; i < pc; i++) d->pal[i] = (uint16_t)(b[8 + i * 2] | (b[9 + i * 2] << 8));
    d->bytes = (uint8_t *)mrb_malloc(mrb, pb + hb);
    memcpy(d->bytes, b + at, pb);
    if (at + pb + hb <= n) {
        memcpy(d->bytes + pb, b + at + pb, hb);
    } else {
        memset(d->bytes + pb, 0, hb);   // a file without the hitbox
    }
    dot_setup(d);
    return obj;
}

static void dot_save(mrb_state *mrb, a512_dot_t *d, const char *path)
{
    uint8_t head[8 + 32];
    memcpy(head, "A5DI", 4);
    head[4] = 1;
    head[5] = (uint8_t)d->w;
    head[6] = (uint8_t)d->h;
    head[7] = (uint8_t)d->n;
    for (int i = 0; i < d->n; i++) {
        head[8 + i * 2] = (uint8_t)(d->pal[i] & 0xFF);
        head[9 + i * 2] = (uint8_t)(d->pal[i] >> 8);
    }
    fmrb_file_t f = NULL;
    if (fmrb_hal_file_open(path, FMRB_O_WRONLY | FMRB_O_CREAT | FMRB_O_TRUNC, &f) != FMRB_OK) {
        mrb_raise(mrb, E_RUNTIME_ERROR, "cannot write dot image");
    }
    size_t wrote = 0;
    size_t total = (size_t)(d->pb + d->hrow * d->h);
    fmrb_err_t r = fmrb_hal_file_write(f, head, 8 + d->n * 2, &wrote);
    if (r == FMRB_OK) r = fmrb_hal_file_write(f, d->bytes, total, &wrote);
    fmrb_hal_file_close(f);
    if (r != FMRB_OK) mrb_raise(mrb, E_RUNTIME_ERROR, "cannot write dot image");
}

/* ---- Dot ------------------------------------------------------------------ */

static mrb_value dot_s_load(mrb_state *mrb, mrb_value self)
{
    mrb_value path;
    mrb_get_args(mrb, "o", &path);
    return dot_load(mrb, mrb_class_ptr(self), path, false);
}

#define DOT_INT(name, field) \
    static mrb_value name(mrb_state *mrb, mrb_value self) { return mrb_fixnum_value(dot_of(mrb, self)->field); }

DOT_INT(dot_width, w)
DOT_INT(dot_height, h)
DOT_INT(dot_painted_left, pl)
DOT_INT(dot_painted_top, pt)
DOT_INT(dot_painted_right, pr)
DOT_INT(dot_painted_bottom, pbm)

// Index 0 is left out. A run of one colour in a row is one fill_rect
// (AREA512 draws dot by dot; the result is the same).
static void dot_draw(mrb_state *mrb, a512_dot_t *d, a512_surf_t *s, int x, int y)
{
    if (!d->bytes) return;
    int c332[16];
    for (int i = 1; i < d->n; i++) c332[i] = a512_color(mrb, s, d->rgb[i]);
    for (int dy = 0; dy < d->h; dy++) {
        int dx = 0;
        while (dx < d->w) {
            int c = dot_index(d, dx, dy);
            int n = 1;
            while (dx + n < d->w && dot_index(d, dx + n, dy) == c) n++;
            if (c != 0) a512_fill_rect(mrb, s, x + dx, y + dy, n, 1, c < d->n ? c332[c] : 0);
            dx += n;
        }
    }
}

static mrb_value dot_push(mrb_state *mrb, mrb_value self)
{
    mrb_value sp;
    mrb_int x, y;
    mrb_get_args(mrb, "oii", &sp, &x, &y);
    a512_dot_t *d = dot_of(mrb, self);
    a512_surf_t s;
    a512_surf_get(mrb, sp, &s);
    dot_draw(mrb, d, &s, (int)x, (int)y);
    a512_surf_close(mrb, &s);
    return mrb_nil_value();
}

static mrb_value dot_delete(mrb_state *mrb, mrb_value self)
{
    a512_dot_t *d = dot_of(mrb, self);
    mrb_free(mrb, d->bytes);
    d->bytes = NULL;
    return mrb_nil_value();
}

static bool dot_at(const a512_dot_t *d, int x, int y, bool hitbox)
{
    return hitbox ? dot_hit(d, x, y) : dot_index(d, x, y) != 0;
}

static mrb_value dot_s_overlap(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value a, b, hb = mrb_false_value();
    mrb_int ax, ay, bx, by;
    mrb_get_args(mrb, "oiioii|o", &a, &ax, &ay, &b, &bx, &by, &hb);
    if (!mrb_data_p(a) || DATA_TYPE(a) != &dot_type || !mrb_data_p(b) || DATA_TYPE(b) != &dot_type) {
        mrb_raise(mrb, E_TYPE_ERROR, "expected Dot");
    }
    a512_dot_t *da = dot_of(mrb, a);
    a512_dot_t *db = dot_of(mrb, b);
    bool use = mrb_test(hb);
    int l = use ? da->hit[0] : da->pl;
    int t = use ? da->hit[1] : da->pt;
    int r = use ? da->hit[2] : da->pr;
    int bt = use ? da->hit[3] : da->pbm;
    for (int y = t; y <= bt; y++) {
        for (int x = l; x <= r; x++) {
            if (dot_at(da, x, y, use) && dot_at(db, (int)(ax + x - bx), (int)(ay + y - by), use)) {
                return mrb_true_value();
            }
        }
    }
    return mrb_false_value();
}

/* ---- the editor (core/dot_editor.c, dot_draw.c) -------------------------- */

#define CL 4        // canvas left
#define CT 3        // canvas top
#define CELL 4
#define PL 140      // palette left
#define PT 4
#define TILE 14
#define GAP 1
#define COLS 4
#define HIT_X (140 + 4 * 15)
#define PREV_X 140
#define PREV_Y 70
#define ST_X 140
#define ST_Y 110
#define C_BG 0x111111
#define C_TEXT 0xDDDDDD
#define C_GRID 0x222222
#define C_CURSOR 0xFFFFFF
#define C_EMPTY 0x303840
#define C_FRAME 0x695AFF
#define C_HIT 0x00FF87

enum { SEL_COLOR, SEL_HIT_ADD, SEL_HIT_DEL };

typedef struct {
    bool open;
    int cx, cy, color, sel;
    bool pen, grid;
    char path[DOT_PATH_MAX];
} a512_editor_t;

FMRB_EXT_RAM_BSS_ATTR static a512_editor_t ed;

void a512_dot_reset(void)
{
    memset(&ed, 0, sizeof(ed));
}

static a512_dot_t *edit_dot(mrb_state *mrb, struct RClass *c)
{
    mrb_value v = mrb_iv_get(mrb, mrb_obj_value(c), mrb_intern_lit(mrb, "@_edit"));
    if (!mrb_data_p(v) || DATA_TYPE(v) != &dot_type) return NULL;
    return dot_of(mrb, v);
}

static int c3(mrb_state *mrb, a512_surf_t *s, uint32_t rgb)
{
    return a512_color(mrb, s, rgb);
}

static int cell_color(mrb_state *mrb, a512_surf_t *s, a512_dot_t *d, int i)
{
    return c3(mrb, s, i == 0 ? C_EMPTY : d->rgb[i]);
}

static void ed_cell(mrb_state *mrb, a512_surf_t *s, a512_dot_t *d, int x, int y)
{
    int l = CL + x * CELL;
    int t = CT + y * CELL;
    a512_fill_rect(mrb, s, l, t, CELL, CELL, cell_color(mrb, s, d, dot_index(d, x, y)));
    if (ed.grid) {
        a512_line(mrb, s, l, t, l + CELL - 1, t, c3(mrb, s, C_GRID));
        a512_line(mrb, s, l, t, l, t + CELL - 1, c3(mrb, s, C_GRID));
    }
    if (ed.sel != SEL_COLOR && dot_hit(d, x, y)) a512_fill_rect(mrb, s, l + 1, t + 1, 3, 3, c3(mrb, s, C_HIT));
    if (x == ed.cx && y == ed.cy) a512_rect(mrb, s, l, t, CELL, CELL, c3(mrb, s, C_CURSOR));
}

static bool light(uint32_t rgb)
{
    return (299 * ((rgb >> 16) & 0xFF) + 587 * ((rgb >> 8) & 0xFF) + 114 * (rgb & 0xFF)) / 1000 > 127;
}

static void ed_tile(mrb_state *mrb, a512_surf_t *s, int l, int t, uint32_t rgb, char ch, bool selected)
{
    a512_fill_rect(mrb, s, l, t, TILE, TILE, c3(mrb, s, rgb));
    int w = a512_text_width(mrb, 10, &ch, 1);
    a512_text(mrb, s, l + (TILE - w) / 2, t + (TILE - 10) / 2, &ch, 1, c3(mrb, s, light(rgb) ? 0x000000 : 0xFFFFFF));
    if (selected) a512_rect(mrb, s, l, t, TILE, TILE, c3(mrb, s, C_FRAME));
}

static void ed_palette(mrb_state *mrb, a512_surf_t *s, a512_dot_t *d)
{
    s->font = 10;
    for (int i = 0; i < d->n; i++) {
        int l = PL + (i % COLS) * (TILE + GAP);
        int t = PT + (i / COLS) * (TILE + GAP);
        char ch = (char)(i < 10 ? '0' + i : 'a' + i - 10);
        ed_tile(mrb, s, l, t, i == 0 ? C_EMPTY : d->rgb[i], ch, ed.sel == SEL_COLOR && i == ed.color);
    }
    ed_tile(mrb, s, HIT_X, PT, C_HIT, 'x', ed.sel == SEL_HIT_ADD);
    ed_tile(mrb, s, HIT_X, PT + TILE + GAP, C_EMPTY, 'z', ed.sel == SEL_HIT_DEL);
    s->font = 12;
}

static void ed_preview(mrb_state *mrb, a512_surf_t *s, a512_dot_t *d)
{
    a512_fill_rect(mrb, s, PREV_X, PREV_Y, d->w, d->h, c3(mrb, s, C_BG));
    dot_draw(mrb, d, s, PREV_X, PREV_Y);
}

static void ed_status(mrb_state *mrb, a512_surf_t *s)
{
    char sel[16];
    if (ed.sel == SEL_COLOR) {
        snprintf(sel, sizeof(sel), "c%d", ed.color);
    } else {
        snprintf(sel, sizeof(sel), "%s", ed.sel == SEL_HIT_DEL ? "delhit" : "hit");
    }
    char line[48];
    int n = snprintf(line, sizeof(line), "%s %d,%d %s", ed.pen ? "pen" : "move", ed.cx, ed.cy, sel);
    a512_fill_rect(mrb, s, ST_X, ST_Y, A512_SCREEN_W - ST_X, 16, c3(mrb, s, C_BG));
    a512_text(mrb, s, ST_X, ST_Y, line, n, c3(mrb, s, C_TEXT));
}

// The whole canvas in a few commands: the empty colour, runs of painted
// cells, the grid as whole lines, then the hitbox marks and the cursor. Each
// cell ends up as ed_cell would draw it.
static void ed_canvas(mrb_state *mrb, a512_surf_t *s, a512_dot_t *d)
{
    int w = d->w, h = d->h;
    a512_fill_rect(mrb, s, CL, CT, w * CELL, h * CELL, c3(mrb, s, C_EMPTY));
    for (int y = 0; y < h; y++) {
        int x = 0;
        while (x < w) {
            int i = dot_index(d, x, y);
            int n = 1;
            while (x + n < w && dot_index(d, x + n, y) == i) n++;
            if (i != 0) a512_fill_rect(mrb, s, CL + x * CELL, CT + y * CELL, n * CELL, CELL, cell_color(mrb, s, d, i));
            x += n;
        }
    }
    if (ed.grid) {
        int g = c3(mrb, s, C_GRID);
        for (int k = 0; k < h; k++) a512_line(mrb, s, CL, CT + k * CELL, CL + w * CELL - 1, CT + k * CELL, g);
        for (int k = 0; k < w; k++) a512_line(mrb, s, CL + k * CELL, CT, CL + k * CELL, CT + h * CELL - 1, g);
    }
    if (ed.sel != SEL_COLOR) {
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                if (dot_hit(d, x, y)) a512_fill_rect(mrb, s, CL + x * CELL + 1, CT + y * CELL + 1, 3, 3, c3(mrb, s, C_HIT));
            }
        }
    }
    a512_rect(mrb, s, CL + ed.cx * CELL, CT + ed.cy * CELL, CELL, CELL, c3(mrb, s, C_CURSOR));
}

static void ed_draw_all(mrb_state *mrb, a512_dot_t *d)
{
    a512_surf_t S;
    a512_surf_screen(mrb, &S, 12);
    a512_fill_rect(mrb, &S, 0, 0, S.w, S.h, c3(mrb, &S, C_BG));
    ed_canvas(mrb, &S, d);
    ed_palette(mrb, &S, d);
    ed_preview(mrb, &S, d);
    ed_status(mrb, &S);
    a512_present(mrb, &S);
}

static void ed_paint(a512_dot_t *d)
{
    if (ed.sel == SEL_COLOR) {
        dot_set_index(d, ed.cx, ed.cy, ed.color);
    } else {
        dot_set_hit(d, ed.cx, ed.cy, ed.sel == SEL_HIT_ADD);
    }
}

// Dot._edit_open(path): a 32x32 image only; an empty file starts blank.
static mrb_value dot_s_edit_open(mrb_state *mrb, mrb_value self)
{
    mrb_value path;
    mrb_get_args(mrb, "o", &path);
    struct RClass *c = mrb_class_ptr(self);
    mrb_value dot = dot_load(mrb, c, path, true);
    a512_dot_t *d = dot_of(mrb, dot);
    if (d->w != 32 || d->h != 32) mrb_raise(mrb, E_RUNTIME_ERROR, "Unsupported size");
    memset(&ed, 0, sizeof(ed));
    dot_path(mrb, path, ed.path);
    ed.color = 1;
    ed.sel = SEL_COLOR;
    ed.grid = true;
    mrb_iv_set(mrb, self, mrb_intern_lit(mrb, "@_edit"), dot);
    ed.open = true;
    ed_draw_all(mrb, d);
    return mrb_true_value();
}

// Dot._edit_key(key) -> true while the editor stays (false after q).
static mrb_value dot_s_edit_key(mrb_state *mrb, mrb_value self)
{
    mrb_value k;
    mrb_get_args(mrb, "o", &k);
    struct RClass *c = mrb_class_ptr(self);
    a512_dot_t *d = edit_dot(mrb, c);
    if (!ed.open || !d) return mrb_false_value();
    if (!mrb_string_p(k) || RSTRING_LEN(k) < 1) return mrb_true_value();
    uint8_t b = (uint8_t)RSTRING_PTR(k)[0];
    int ox = ed.cx, oy = ed.cy, ocolor = ed.color, osel = ed.sel;
    bool ogrid = ed.grid;

    int ci = -1;
    if (b >= '0' && b <= '9') ci = b - '0';
    if (b >= 'a' && b <= 'f') ci = b - 'a' + 10;
    if (ci >= 0) {
        if (ci < d->n) {
            ed.color = ci;
            ed.sel = SEL_COLOR;
        }
    } else if (b == 'h' || b == 'l' || b == 'k' || b == 'j') {
        int x = ed.cx, y = ed.cy;
        if (b == 'h') x--;
        if (b == 'l') x++;
        if (b == 'k') y--;
        if (b == 'j') y++;
        if (x < 0) x = 0;
        if (y < 0) y = 0;
        if (x >= d->w) x = d->w - 1;
        if (y >= d->h) y = d->h - 1;
        ed.cx = x;
        ed.cy = y;
        if (ed.pen) ed_paint(d);
    } else if (b == ' ') {
        ed_paint(d);
    } else if (b == 'p') {
        ed.pen = !ed.pen;
        if (ed.pen) ed_paint(d);
    } else if (b == 'g') {
        ed.grid = !ed.grid;
    } else if (b == 'x') {
        ed.sel = SEL_HIT_ADD;
    } else if (b == 'z') {
        ed.sel = SEL_HIT_DEL;
    } else if (b == 's') {
        dot_save(mrb, d, ed.path);
        return mrb_true_value();
    } else if (b == 'q') {
        ed.open = false;
        mrb_iv_set(mrb, self, mrb_intern_lit(mrb, "@_edit"), mrb_nil_value());
        return mrb_false_value();
    }

    if (ed.grid != ogrid || (ed.sel == SEL_COLOR) != (osel == SEL_COLOR)) {
        ed_draw_all(mrb, d);
        return mrb_true_value();
    }
    a512_surf_t S;
    a512_surf_screen(mrb, &S, 12);
    ed_cell(mrb, &S, d, ox, oy);
    ed_cell(mrb, &S, d, ed.cx, ed.cy);
    if (ed.color != ocolor || ed.sel != osel) ed_palette(mrb, &S, d);
    ed_preview(mrb, &S, d);
    ed_status(mrb, &S);
    a512_present(mrb, &S);
    return mrb_true_value();
}

void a512_dot_define(mrb_state *mrb)
{
    struct RClass *c = mrb_define_class(mrb, "Dot", mrb->object_class);
    MRB_SET_INSTANCE_TT(c, MRB_TT_CDATA);
    mrb_undef_class_method(mrb, c, "new");
    mrb_define_class_method(mrb, c, "load", dot_s_load, MRB_ARGS_REQ(1));
    mrb_define_class_method(mrb, c, "overlap?", dot_s_overlap, MRB_ARGS_ARG(6, 1));
    mrb_define_class_method(mrb, c, "_edit_open", dot_s_edit_open, MRB_ARGS_REQ(1));
    mrb_define_class_method(mrb, c, "_edit_key", dot_s_edit_key, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, c, "width", dot_width, MRB_ARGS_NONE());
    mrb_define_method(mrb, c, "height", dot_height, MRB_ARGS_NONE());
    mrb_define_method(mrb, c, "painted_left", dot_painted_left, MRB_ARGS_NONE());
    mrb_define_method(mrb, c, "painted_top", dot_painted_top, MRB_ARGS_NONE());
    mrb_define_method(mrb, c, "painted_right", dot_painted_right, MRB_ARGS_NONE());
    mrb_define_method(mrb, c, "painted_bottom", dot_painted_bottom, MRB_ARGS_NONE());
    mrb_define_method(mrb, c, "push", dot_push, MRB_ARGS_REQ(3));
    mrb_define_method(mrb, c, "delete", dot_delete, MRB_ARGS_NONE());
}
