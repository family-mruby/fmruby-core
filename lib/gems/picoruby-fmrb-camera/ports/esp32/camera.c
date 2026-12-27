/*
 * Camera: still pictures from the machine's camera (doc/camera/plan.md),
 * through components/fmrb_camera. Only the firmware of a board with a camera
 * has this gem.
 *
 *   cam = Camera.open(320, 180)
 *   gray = cam.capture(:gray)
 *   cam.pixels(:rgb332)          the same picture in another form
 *   cam.save("/home/a.bmp")      mrblib/camera.rb
 *   cam.close
 *
 * The camera belongs to the task that opened it. It goes back with close, with
 * the collector, and at the latest when the app ends (main/app).
 */
#include <mruby.h>
#include <mruby/class.h>
#include <mruby/data.h>
#include <mruby/error.h>
#include <mruby/string.h>

#include "fmrb_app.h"
#include "fmrb_camera.h"

typedef struct {
    int w, h;
    int given;  // bytes of pictures since the last collection
    bool open;
} cam_t;

static void cam_free(mrb_state *mrb, void *p)
{
    cam_t *c = p;
    if (c && c->open) fmrb_camera_close();
    mrb_free(mrb, c);
}

static const struct mrb_data_type cam_type = { "Camera", cam_free };

static void check(mrb_state *mrb, const char *err)
{
    if (err) mrb_raise(mrb, mrb_class_get_under(mrb, mrb_class_get(mrb, "Camera"), "Error"), err);
}

static cam_t *get(mrb_state *mrb, mrb_value self)
{
    cam_t *c = mrb_data_get_ptr(mrb, self, &cam_type);
    if (!c || !c->open) check(mrb, "the camera is closed");
    return c;
}

static mrb_value cam_open(mrb_state *mrb, mrb_value klass)
{
    mrb_int w = 320, h = 180;
    mrb_get_args(mrb, "|ii", &w, &h);
    int max_w, max_h;
    fmrb_camera_max_size(&max_w, &max_h);
    if (w < FMRB_CAMERA_MIN_SIDE || h < FMRB_CAMERA_MIN_SIDE || w > max_w || h > max_h) {
        mrb_raisef(mrb, E_ARGUMENT_ERROR, "the size is %dx%d to %dx%d",
                   (mrb_int)FMRB_CAMERA_MIN_SIDE, (mrb_int)FMRB_CAMERA_MIN_SIDE, (mrb_int)max_w, (mrb_int)max_h);
    }
    const fmrb_app_task_context_t *ctx = fmrb_current();
    if (ctx && (ctx->movable || ctx->load_mode == FMRB_LOAD_MODE_CHECKPOINT)) {
        check(mrb, "a movable app cannot have the camera: it stays with this machine");
    }
    struct RData *d = mrb_data_object_alloc(mrb, mrb_class_ptr(klass), NULL, &cam_type);
    cam_t *c = mrb_calloc(mrb, 1, sizeof(*c));
    d->data = c;
    c->w = (int)w;
    c->h = (int)h;
    check(mrb, fmrb_camera_open(c->w, c->h));
    c->open = true;
    return mrb_obj_value(d);
}

static mrb_value cam_close(mrb_state *mrb, mrb_value self)
{
    cam_t *c = mrb_data_get_ptr(mrb, self, &cam_type);
    if (c && c->open) {
        fmrb_camera_close();
        c->open = false;
    }
    return mrb_nil_value();
}

static mrb_value cam_closed_p(mrb_state *mrb, mrb_value self)
{
    const cam_t *c = mrb_data_get_ptr(mrb, self, &cam_type);
    return mrb_bool_value(!c || !c->open);
}

static mrb_value cam_width(mrb_state *mrb, mrb_value self)
{
    return mrb_int_value(mrb, get(mrb, self)->w);
}

static mrb_value cam_height(mrb_state *mrb, mrb_value self)
{
    return mrb_int_value(mrb, get(mrb, self)->h);
}

static fmrb_camera_format_t format_arg(mrb_state *mrb)
{
    const mrb_sym rgb332 = mrb_intern_lit(mrb, "rgb332");
    mrb_sym name = rgb332;
    mrb_get_args(mrb, "|n", &name);
    if (name == mrb_intern_lit(mrb, "gray")) return FMRB_CAMERA_GRAY;
    if (name != rgb332) mrb_raisef(mrb, E_ARGUMENT_ERROR, "the form is :gray or :rgb332, not %n", name);
    return FMRB_CAMERA_RGB332;
}

// The collector counts objects, not bytes: an app that shows pictures makes
// few objects, and its old pictures would fill the pool up to its limit.
#define COLLECT_EVERY (512 * 1024)

static mrb_value picture(mrb_state *mrb, cam_t *c, fmrb_camera_format_t format)
{
    c->given += c->w * c->h;
    if (c->given > COLLECT_EVERY) {
        mrb_full_gc(mrb);
        c->given = c->w * c->h;
    }
    mrb_value s = mrb_str_new(mrb, NULL, (mrb_int)c->w * c->h);
    check(mrb, fmrb_camera_read(format, (uint8_t *)RSTRING_PTR(s)));
    return s;
}

static mrb_value cam_capture(mrb_state *mrb, mrb_value self)
{
    const fmrb_camera_format_t format = format_arg(mrb);
    cam_t *c = get(mrb, self);
    check(mrb, fmrb_camera_capture());
    return picture(mrb, c, format);
}

static mrb_value cam_pixels(mrb_state *mrb, mrb_value self)
{
    const fmrb_camera_format_t format = format_arg(mrb);
    return picture(mrb, get(mrb, self), format);
}

/* _bmp_rows(y, n): for save */
static mrb_value cam_bmp_rows(mrb_state *mrb, mrb_value self)
{
    mrb_int y, n;
    mrb_get_args(mrb, "ii", &y, &n);
    const cam_t *c = get(mrb, self);
    if (y < 0 || n < 1 || y > c->h || n > c->h - y) mrb_raise(mrb, E_ARGUMENT_ERROR, "no such rows");
    mrb_value s = mrb_str_new(mrb, NULL, (mrb_int)((c->w * 3 + 3) / 4 * 4) * n);
    check(mrb, fmrb_camera_read_bmp((int)y, (int)n, (uint8_t *)RSTRING_PTR(s)));
    return s;
}

void mrb_fmrb_camera_init(mrb_state *mrb)
{
    struct RClass *k = mrb_define_class(mrb, "Camera", mrb->object_class);
    MRB_SET_INSTANCE_TT(k, MRB_TT_CDATA);
    mrb_undef_class_method(mrb, k, "new");
    mrb_define_class_under(mrb, k, "Error", E_STANDARD_ERROR);
    mrb_define_class_method(mrb, k, "open", cam_open, MRB_ARGS_OPT(2));
    mrb_define_method(mrb, k, "close", cam_close, MRB_ARGS_NONE());
    mrb_define_method(mrb, k, "closed?", cam_closed_p, MRB_ARGS_NONE());
    mrb_define_method(mrb, k, "width", cam_width, MRB_ARGS_NONE());
    mrb_define_method(mrb, k, "height", cam_height, MRB_ARGS_NONE());
    mrb_define_method(mrb, k, "capture", cam_capture, MRB_ARGS_OPT(1));
    mrb_define_method(mrb, k, "pixels", cam_pixels, MRB_ARGS_OPT(1));
    mrb_define_method(mrb, k, "_bmp_rows", cam_bmp_rows, MRB_ARGS_REQ(2));
}
