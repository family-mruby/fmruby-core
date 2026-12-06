/*
 * picoruby-fmrb-area512: WidgetList and WidgetTextView.
 *
 * Written from the C of AREA512 (https://github.com/engneer-hamachan/area512,
 * MIT License, Copyright (c) 2026 hamachang): picoruby-area512-widget's
 * core/list.c and core/text_view.c, with the same limits (128 rows of 39 and
 * 11 bytes; 2047 bytes of text). See a512.h.
 *
 * A list keeps its rows in the VM (mrb_malloc), grown as rows are added, not
 * the 6.6 KB of AREA512's fixed table.
 */
#include <string.h>

#include <mruby.h>
#include <mruby/class.h>
#include <mruby/data.h>
#include <mruby/string.h>

#include "a512.h"

#define LIST_MAX_ROWS 128
#define LIST_TEXT_MAX 40   // 39 bytes and the end
#define LIST_TAG_MAX 12    // 11 bytes and the end
#define VIEW_MAX 2048      // 2047 bytes
#define VIEW_MAX_LINES 256

/* ---- WidgetList ---------------------------------------------------------- */

typedef struct {
    char text[LIST_TEXT_MAX];
    char tag[LIST_TAG_MAX];
    uint8_t mark;
} a512_row_t;

typedef struct {
    int x, y, w, h;
    int index, top, count, cap;
    bool show_marks;
    char empty_text[LIST_TEXT_MAX];
    a512_row_t *rows;
} a512_list_t;

static void list_free(mrb_state *mrb, void *p)
{
    a512_list_t *l = (a512_list_t *)p;
    if (!l) return;
    mrb_free(mrb, l->rows);
    mrb_free(mrb, l);
}

static const struct mrb_data_type list_type = {"WidgetList", list_free};

static a512_list_t *list_of(mrb_state *mrb, mrb_value self)
{
    return (a512_list_t *)mrb_data_get_ptr(mrb, self, &list_type);
}

// Copy at most max bytes of s, cut on a character boundary.
static void cut_copy(char *dst, int max, mrb_value s)
{
    const char *p = RSTRING_PTR(s);
    int n = (int)RSTRING_LEN(s);
    if (n > max) n = a512_prev_char(p, max + 1);
    memcpy(dst, p, n);
    dst[n] = 0;
}

static mrb_value to_s(mrb_state *mrb, mrb_value v)
{
    return mrb_string_p(v) ? v : mrb_obj_as_string(mrb, v);
}

static int list_rows(const a512_list_t *l)
{
    int r = l->h / A512_ROW_H;
    return r > 0 ? r : 1;
}

static void list_clamp(a512_list_t *l)
{
    int n = l->count;
    if (n == 0) {
        l->index = 0;
        l->top = 0;
        return;
    }
    if (l->index < 0) l->index = 0;
    if (l->index >= n) l->index = n - 1;
    int r = list_rows(l);
    if (l->index < l->top) l->top = l->index;
    if (l->index >= l->top + r) l->top = l->index - r + 1;
    int mt = n - r;
    if (mt < 0) mt = 0;
    if (l->top > mt) l->top = mt;
    if (l->top < 0) l->top = 0;
}

static mrb_value l_init(mrb_state *mrb, mrb_value self)
{
    a512_list_t *l = (a512_list_t *)mrb_malloc(mrb, sizeof(a512_list_t));
    memset(l, 0, sizeof(*l));
    l->y = A512_BODY_TOP;
    l->w = A512_SCREEN_W;
    l->h = A512_BODY_H;
    strcpy(l->empty_text, "No items");
    mrb_data_init(self, l, &list_type);
    return self;
}

static mrb_value l_area(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y, w, h;
    mrb_get_args(mrb, "iiii", &x, &y, &w, &h);
    a512_list_t *l = list_of(mrb, self);
    l->x = (int)x;
    l->y = (int)y;
    l->w = (int)w;
    l->h = (int)h;
    list_clamp(l);
    return mrb_nil_value();
}

static mrb_value l_clear(mrb_state *mrb, mrb_value self)
{
    a512_list_t *l = list_of(mrb, self);
    l->index = 0;
    l->top = 0;
    l->count = 0;
    return mrb_nil_value();
}

static mrb_value l_add(mrb_state *mrb, mrb_value self)
{
    mrb_value text, tag = mrb_nil_value();
    mrb_get_args(mrb, "o|o", &text, &tag);
    a512_list_t *l = list_of(mrb, self);
    if (l->count >= LIST_MAX_ROWS) return mrb_nil_value();
    text = to_s(mrb, text);
    tag = mrb_nil_p(tag) ? mrb_str_new_lit(mrb, "") : to_s(mrb, tag);
    if (l->count >= l->cap) {
        int cap = l->cap ? l->cap * 2 : 8;
        if (cap > LIST_MAX_ROWS) cap = LIST_MAX_ROWS;
        l->rows = (a512_row_t *)mrb_realloc(mrb, l->rows, sizeof(a512_row_t) * cap);
        l->cap = cap;
    }
    a512_row_t *r = &l->rows[l->count++];
    cut_copy(r->text, LIST_TEXT_MAX - 1, text);
    cut_copy(r->tag, LIST_TAG_MAX - 1, tag);
    r->mark = 0;
    return mrb_nil_value();
}

static mrb_value l_set_empty_text(mrb_state *mrb, mrb_value self)
{
    mrb_value text;
    mrb_get_args(mrb, "o", &text);
    cut_copy(list_of(mrb, self)->empty_text, LIST_TEXT_MAX - 1, to_s(mrb, text));
    return text;
}

static mrb_value l_set_show_marks(mrb_state *mrb, mrb_value self)
{
    mrb_value v;
    mrb_get_args(mrb, "o", &v);
    list_of(mrb, self)->show_marks = mrb_test(v);
    return v;
}

static mrb_value l_toggle_mark(mrb_state *mrb, mrb_value self)
{
    a512_list_t *l = list_of(mrb, self);
    if (l->index < l->count) l->rows[l->index].mark = !l->rows[l->index].mark;
    return mrb_nil_value();
}

static mrb_value l_mark(mrb_state *mrb, mrb_value self)
{
    mrb_int i;
    mrb_value marked;
    mrb_get_args(mrb, "io", &i, &marked);
    a512_list_t *l = list_of(mrb, self);
    if (i >= 0 && i < l->count) l->rows[i].mark = mrb_test(marked) ? 1 : 0;
    return mrb_nil_value();
}

static mrb_value l_marked_p(mrb_state *mrb, mrb_value self)
{
    mrb_int i;
    mrb_get_args(mrb, "i", &i);
    a512_list_t *l = list_of(mrb, self);
    return mrb_bool_value(i >= 0 && i < l->count && l->rows[i].mark);
}

static mrb_value l_count(mrb_state *mrb, mrb_value self)
{
    return mrb_fixnum_value(list_of(mrb, self)->count);
}

static mrb_value l_index(mrb_state *mrb, mrb_value self)
{
    return mrb_fixnum_value(list_of(mrb, self)->index);
}

static mrb_value l_set_index(mrb_state *mrb, mrb_value self)
{
    mrb_int i;
    mrb_get_args(mrb, "i", &i);
    a512_list_t *l = list_of(mrb, self);
    l->index = (int)i;
    list_clamp(l);
    return mrb_fixnum_value(l->index);
}

static mrb_value l_top(mrb_state *mrb, mrb_value self)
{
    return mrb_fixnum_value(list_of(mrb, self)->top);
}

// -1 up, 1 down, 0 another key (UP/k/; and DOWN/j/., as AREA512).
static int nav_delta(mrb_value key)
{
    const char *p = RSTRING_PTR(key);
    mrb_int n = RSTRING_LEN(key);
    if ((n == 2 && memcmp(p, "UP", 2) == 0) || (n == 1 && (p[0] == 'k' || p[0] == ';'))) return -1;
    if ((n == 4 && memcmp(p, "DOWN", 4) == 0) || (n == 1 && (p[0] == 'j' || p[0] == '.'))) return 1;
    return 0;
}

static mrb_value l_handle(mrb_state *mrb, mrb_value self)
{
    mrb_value key;
    mrb_get_args(mrb, "S", &key);
    int d = nav_delta(key);
    if (d == 0) return mrb_false_value();
    a512_list_t *l = list_of(mrb, self);
    l->index += d;
    list_clamp(l);
    return mrb_true_value();
}

static mrb_value l_draw(mrb_state *mrb, mrb_value self)
{
    mrb_value sp;
    mrb_get_args(mrb, "o", &sp);
    a512_list_t *l = list_of(mrb, self);
    a512_surf_t S;
    a512_surf_get(mrb, sp, &S);
    a512_surf_t *s = &S;
    int c_text = a512_color(mrb, s, a512_theme[A512_TH_TEXT]);
    if (l->count == 0) {
        int len = (int)strlen(l->empty_text);
        int w = a512_text_width(mrb, s->font, l->empty_text, len);
        a512_text(mrb, s, l->x + (l->w - w) / 2, a512_vc(l->y, l->h), l->empty_text, len, c_text);
        a512_surf_close(mrb, s);
        return mrb_nil_value();
    }
    int c_sel = a512_color(mrb, s, a512_theme[A512_TH_SEL]);
    int c_box = a512_color(mrb, s, a512_theme[A512_TH_BOX]);
    int c_emph = a512_color(mrb, s, a512_theme[A512_TH_EMPH]);
    int r = list_rows(l);
    for (int row = 0; row < r; row++) {
        int i = l->top + row;
        if (i >= l->count) break;
        int y = l->y + row * A512_ROW_H;
        a512_row_t *rw = &l->rows[i];
        bool sel = i == l->index;
        if (sel) {
            a512_fill_rect(mrb, s, l->x, y, l->w - 4, A512_ROW_H - 1, c_box);
            a512_rect(mrb, s, l->x, y, l->w - 4, A512_ROW_H - 1, c_sel);
        }
        int color = sel ? c_sel : c_text;
        int ty = a512_vc(y, A512_ROW_H);
        int x = l->x + 3;
        if (l->show_marks) {
            a512_text(mrb, s, x, ty, rw->mark ? "[x]" : "[ ]", 3, color);
            x += 24;
        }
        int tl = (int)strlen(rw->tag);
        if (tl > 0) {
            a512_text(mrb, s, x, ty, rw->tag, tl, c_emph);
            x += a512_text_width(mrb, s->font, rw->tag, tl) + 6;
        }
        int cw = l->w - 6 - (x - l->x);
        a512_text_clip(mrb, s, x, ty, rw->text, (int)strlen(rw->text), cw, color);
    }
    a512_draw_scrollbar(mrb, s, l->x + l->w - 2, l->y, l->h, l->top, r, l->count);
    a512_surf_close(mrb, s);
    return mrb_nil_value();
}

static mrb_value l_delete(mrb_state *mrb, mrb_value self)
{
    a512_list_t *l = list_of(mrb, self);
    l->index = 0;
    l->top = 0;
    l->count = 0;
    l->cap = 0;
    mrb_free(mrb, l->rows);
    l->rows = NULL;
    return mrb_nil_value();
}

/* ---- WidgetTextView ------------------------------------------------------ */

typedef struct {
    int x, y, w, h;
    int scroll;
    char *text;            // VIEW_MAX at most, NUL-terminated
    int len;
    uint16_t *lines;       // start, length pairs for wrapped_w/wrapped_font
    int nlines;
    int wrapped_w, wrapped_font;
} a512_view_t;

static void view_free(mrb_state *mrb, void *p)
{
    a512_view_t *v = (a512_view_t *)p;
    if (!v) return;
    mrb_free(mrb, v->text);
    mrb_free(mrb, v->lines);
    mrb_free(mrb, v);
}

static const struct mrb_data_type view_type = {"WidgetTextView", view_free};

static a512_view_t *view_of(mrb_state *mrb, mrb_value self)
{
    return (a512_view_t *)mrb_data_get_ptr(mrb, self, &view_type);
}

static mrb_value v_init(mrb_state *mrb, mrb_value self)
{
    a512_view_t *v = (a512_view_t *)mrb_malloc(mrb, sizeof(a512_view_t));
    memset(v, 0, sizeof(*v));
    v->y = A512_BODY_TOP;
    v->w = A512_SCREEN_W;
    v->h = A512_BODY_H;
    v->wrapped_w = -1;
    mrb_data_init(self, v, &view_type);
    return self;
}

static void view_forget(mrb_state *mrb, a512_view_t *v)
{
    mrb_free(mrb, v->lines);
    v->lines = NULL;
    v->nlines = 0;
    v->wrapped_w = -1;
}

static mrb_value v_area(mrb_state *mrb, mrb_value self)
{
    mrb_int x, y, w, h;
    mrb_get_args(mrb, "iiii", &x, &y, &w, &h);
    a512_view_t *v = view_of(mrb, self);
    v->x = (int)x;
    v->y = (int)y;
    v->w = (int)w;
    v->h = (int)h;
    return mrb_nil_value();
}

static mrb_value v_set_text(mrb_state *mrb, mrb_value self)
{
    mrb_value text;
    mrb_get_args(mrb, "o", &text);
    mrb_value t = to_s(mrb, text);
    a512_view_t *v = view_of(mrb, self);
    const char *p = RSTRING_PTR(t);
    int n = (int)RSTRING_LEN(t);
    if (n >= VIEW_MAX) {
        n = VIEW_MAX - 1;
        while (n > 0 && ((uint8_t)p[n] & 0xC0) == 0x80) n--;
    }
    v->text = (char *)mrb_realloc(mrb, v->text, n + 1);
    memcpy(v->text, p, n);
    v->text[n] = 0;
    v->len = n;
    v->scroll = 0;
    view_forget(mrb, v);
    return text;
}

static mrb_value v_scroll(mrb_state *mrb, mrb_value self)
{
    return mrb_fixnum_value(view_of(mrb, self)->scroll);
}

// Only the lower bound here: the upper one needs the wrapped lines, which
// need a sprite (as on AREA512; draw holds it to the end).
static mrb_value v_set_scroll(mrb_state *mrb, mrb_value self)
{
    mrb_int s;
    mrb_get_args(mrb, "i", &s);
    a512_view_t *v = view_of(mrb, self);
    v->scroll = s < 0 ? 0 : (int)s;
    return mrb_fixnum_value(v->scroll);
}

static mrb_value v_handle(mrb_state *mrb, mrb_value self)
{
    mrb_value key;
    mrb_get_args(mrb, "S", &key);
    int d = nav_delta(key);
    if (d == 0) return mrb_false_value();
    a512_view_t *v = view_of(mrb, self);
    v->scroll += d;
    if (v->scroll < 0) v->scroll = 0;
    return mrb_true_value();
}

static void add_line(mrb_state *mrb, a512_view_t *v, int start, int len)
{
    if (!v->lines) {
        v->lines = (uint16_t *)mrb_malloc(mrb, sizeof(uint16_t) * 2 * VIEW_MAX_LINES);
    }
    v->lines[v->nlines * 2] = (uint16_t)start;
    v->lines[v->nlines * 2 + 1] = (uint16_t)len;
    v->nlines++;
}

// AREA512's wrap_lines: break at the last space, or at the character that
// does not fit; a cut with no space to break at leaves an empty line after it.
static void view_wrap(mrb_state *mrb, a512_view_t *v, int font)
{
    if (v->wrapped_w == v->w && v->wrapped_font == font) return;
    view_forget(mrb, v);
    const a512_metrics_t *m = a512_metrics(mrb, font);
    const char *t = v->text ? v->text : "";
    int n = v->len;
    int s = 0;
    while (s < n && v->nlines < VIEW_MAX_LINES) {
        int off = s;
        int last_space = -1;
        int w = 0;
        while (off < n && t[off] != '\n') {
            int nx = a512_next_char(t, n, off);
            if (t[off] == ' ') last_space = off;
            w += a512_char_w(t, n, off, m);
            if (w > v->w) {
                int e = last_space > s ? last_space : off;
                if (e == s) e = nx;
                add_line(mrb, v, s, e - s);
                s = e;
                while (s < n && t[s] == ' ') s++;
                break;
            }
            off = nx;
        }
        if (s != off && off < n && t[off] != '\n') continue;
        if (v->nlines >= VIEW_MAX_LINES) break;
        add_line(mrb, v, s, off - s);
        s = (off < n && t[off] == '\n') ? off + 1 : off;
    }
    if (v->nlines == 0 || (s > 0 && t[s - 1] == '\n')) {
        if (v->nlines < VIEW_MAX_LINES) add_line(mrb, v, s, 0);
    }
    v->wrapped_w = v->w;
    v->wrapped_font = font;
}

static mrb_value v_draw(mrb_state *mrb, mrb_value self)
{
    mrb_value sp;
    mrb_get_args(mrb, "o", &sp);
    a512_view_t *v = view_of(mrb, self);
    a512_surf_t S;
    a512_surf_get(mrb, sp, &S);
    a512_surf_t *s = &S;
    int c = a512_color(mrb, s, a512_theme[A512_TH_TEXT]);
    view_wrap(mrb, v, s->font);
    int total = v->nlines;
    int vis = v->h / A512_ROW_H;
    if (vis <= 0) vis = 1;
    int mx = total - vis;
    if (mx < 0) mx = 0;
    if (v->scroll > mx) v->scroll = mx;
    if (v->scroll < 0) v->scroll = 0;
    for (int row = 0; row < vis; row++) {
        int li = v->scroll + row;
        if (li >= total) break;
        a512_text(mrb, s, v->x, v->y + row * A512_ROW_H, v->text + v->lines[li * 2], v->lines[li * 2 + 1], c);
    }
    a512_draw_scrollbar(mrb, s, v->x + v->w - 2, v->y, v->h, v->scroll, vis, total);
    a512_surf_close(mrb, s);
    return mrb_nil_value();
}

static mrb_value v_delete(mrb_state *mrb, mrb_value self)
{
    a512_view_t *v = view_of(mrb, self);
    mrb_free(mrb, v->text);
    v->text = NULL;
    v->len = 0;
    view_forget(mrb, v);
    return mrb_nil_value();
}

void a512_list_define(mrb_state *mrb)
{
    struct RClass *l = mrb_define_class(mrb, "WidgetList", mrb->object_class);
    MRB_SET_INSTANCE_TT(l, MRB_TT_CDATA);
    mrb_define_const(mrb, l, "MAX_ROWS", mrb_fixnum_value(LIST_MAX_ROWS));
    mrb_define_method(mrb, l, "initialize", l_init, MRB_ARGS_NONE());
    mrb_define_method(mrb, l, "area", l_area, MRB_ARGS_REQ(4));
    mrb_define_method(mrb, l, "clear", l_clear, MRB_ARGS_NONE());
    mrb_define_method(mrb, l, "add", l_add, MRB_ARGS_ARG(1, 1));
    mrb_define_method(mrb, l, "empty_text=", l_set_empty_text, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, l, "show_marks=", l_set_show_marks, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, l, "toggle_mark", l_toggle_mark, MRB_ARGS_NONE());
    mrb_define_method(mrb, l, "mark", l_mark, MRB_ARGS_REQ(2));
    mrb_define_method(mrb, l, "marked?", l_marked_p, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, l, "count", l_count, MRB_ARGS_NONE());
    mrb_define_method(mrb, l, "index", l_index, MRB_ARGS_NONE());
    mrb_define_method(mrb, l, "index=", l_set_index, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, l, "top", l_top, MRB_ARGS_NONE());
    mrb_define_method(mrb, l, "handle", l_handle, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, l, "draw", l_draw, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, l, "delete", l_delete, MRB_ARGS_NONE());

    struct RClass *v = mrb_define_class(mrb, "WidgetTextView", mrb->object_class);
    MRB_SET_INSTANCE_TT(v, MRB_TT_CDATA);
    mrb_define_method(mrb, v, "initialize", v_init, MRB_ARGS_NONE());
    mrb_define_method(mrb, v, "area", v_area, MRB_ARGS_REQ(4));
    mrb_define_method(mrb, v, "text=", v_set_text, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, v, "scroll", v_scroll, MRB_ARGS_NONE());
    mrb_define_method(mrb, v, "scroll=", v_set_scroll, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, v, "handle", v_handle, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, v, "draw", v_draw, MRB_ARGS_REQ(1));
    mrb_define_method(mrb, v, "delete", v_delete, MRB_ARGS_NONE());
}
