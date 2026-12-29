/*
 * StackChan: the app's side of the robot's HTTP API (doc/stackchan/plan.md
 * 4.3), through main/drivers/stackchan. Only the StackChan's firmware has it.
 *
 *   StackChan.serve                      this app answers from now on
 *   StackChan.beat                       every on_update: alive
 *   id, path, body = StackChan.request   nil when there is none
 *   StackChan.reply(id, 200, json)       false when nobody waits any more
 *   StackChan.face = "happy"             what GET /status says
 *   StackChan.showing = "say"            the same
 *   StackChan.status                     GET /status without the board's part, JSON
 *   StackChan.led(0, 40, 40)             every on_update: the LEDs' colour now
 *   StackChan.text("...")                fit to draw, nil when it is not UTF-8
 *   @gfx.create_image(StackChan::PICTURE)    the picture of POST /image
 *   StackChan.speak                      the WAV of POST /speak; its length in ms
 *   StackChan.beep(880, 200)             a tone: Hz, ms
 *   StackChan.volume = 30                0-100
 *   StackChan.mouth                      open to the sound, 0-100; nil without one
 *   StackChan.taking                     "camera" or "record" while one goes on, nil
 *   StackChan.touch                      [front, middle, back], 0-3 each
 *   StackChan.screen                     [x, y] of a finger on the screen, nil
 *   StackChan.setup?                     whether the board has the setup mode
 *   StackChan.setup                      restart into it, for one boot
 *   StackChan.look(yaw: -30, pitch: 50, speed: 50)       [-30.0, 50.0]
 *   StackChan.play([[nil, 22, 250], [nil, 10, 250]])     [yaw, pitch, ms]
 *
 * An app that calls serve and then says nothing for 30 seconds has the board
 * restarted under it.
 */
#include <mruby.h>
#include <mruby/array.h>
#include <mruby/numeric.h>
#include <mruby/string.h>

#include <math.h>

#include "fmrb_stackchan.h"
#include "stackchan_picture.h"

static mrb_value sc_serve(mrb_state *mrb, mrb_value self)
{
    if (stackchan_api_serve() != FMRB_OK) mrb_raise(mrb, E_RUNTIME_ERROR, "only an app can serve");
    return self;
}

static mrb_value sc_beat(mrb_state *mrb, mrb_value self)
{
    (void)mrb;
    stackchan_api_beat();
    return self;
}

static mrb_value sc_request(mrb_state *mrb, mrb_value self)
{
    (void)self;
    uint32_t id;
    const char *path, *body;
    size_t len;
    if (!stackchan_api_take(&id, &path, &body, &len)) return mrb_nil_value();
    mrb_value v[3];
    v[0] = mrb_fixnum_value((mrb_int)id);
    v[1] = mrb_str_new_cstr(mrb, path);
    v[2] = mrb_str_new(mrb, body, (mrb_int)len);
    return mrb_ary_new_from_values(mrb, 3, v);
}

static mrb_value sc_reply(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_int id, status, len;
    const char *json;
    mrb_get_args(mrb, "iis", &id, &status, &json, &len);
    return mrb_bool_value(stackchan_api_answer((uint32_t)id, (int)status, json, (size_t)len));
}

static mrb_value sc_set_face(mrb_state *mrb, mrb_value self)
{
    (void)self;
    const char *name;
    mrb_get_args(mrb, "z", &name);
    if (!stackchan_api_set_face(name)) mrb_raise(mrb, E_ARGUMENT_ERROR, "letters and _ only, 15 at most");
    return mrb_str_new_cstr(mrb, name);
}

static mrb_value sc_set_showing(mrb_state *mrb, mrb_value self)
{
    (void)self;
    const char *name;
    mrb_get_args(mrb, "z", &name);
    if (!stackchan_api_set_showing(name)) mrb_raise(mrb, E_ARGUMENT_ERROR, "letters and _ only, 15 at most");
    return mrb_str_new_cstr(mrb, name);
}

static mrb_value sc_status(mrb_state *mrb, mrb_value self)
{
    (void)self;
    // The robot's part ends with a comma: devctl writes the board's after it.
    char json[322] = "{";
    const size_t n = stackchan_api_status(json + 1, sizeof(json) - 2);
    if (n == 0) mrb_raise(mrb, E_RUNTIME_ERROR, "the status does not fit");
    json[n] = '}';
    return mrb_str_new(mrb, json, (mrb_int)n + 1);
}

static mrb_value sc_led(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_int c[3];
    mrb_get_args(mrb, "iii", &c[0], &c[1], &c[2]);
    for (int i = 0; i < 3; i++) c[i] = c[i] < 0 ? 0 : c[i] > 255 ? 255 : c[i];
    return mrb_bool_value(stackchan_led_show((int)c[0], (int)c[1], (int)c[2]));
}

static mrb_value sc_text(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value in;
    mrb_get_args(mrb, "S", &in);
    const mrb_value out = mrb_str_new(mrb, NULL, SC_TEXT_ROOM(RSTRING_LEN(in)));
    const int n = sc_text_fix(RSTRING_PTR(in), (size_t)RSTRING_LEN(in), RSTRING_PTR(out), stackchan_has_glyph);
    return n < 0 ? mrb_nil_value() : mrb_str_resize(mrb, out, n);
}

static mrb_value sc_speak(mrb_state *mrb, mrb_value self)
{
    (void)mrb;
    (void)self;
    const int ms = stackchan_speak();
    return ms < 0 ? mrb_nil_value() : mrb_fixnum_value(ms);
}

static mrb_value sc_beep(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_int hz, ms;
    mrb_get_args(mrb, "ii", &hz, &ms);
    if (hz < 100 || hz > 4000 || ms < 10 || ms > 2000) {
        mrb_raise(mrb, E_ARGUMENT_ERROR, "100 to 4000 Hz, 10 to 2000 ms");
    }
    return mrb_bool_value(stackchan_beep((int)hz, (int)ms));
}

static mrb_value sc_set_volume(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_int percent;
    mrb_get_args(mrb, "i", &percent);
    if (percent < 0 || percent > 100) mrb_raise(mrb, E_ARGUMENT_ERROR, "0 to 100");
    stackchan_set_volume((int)percent);
    return mrb_fixnum_value(percent);
}

static mrb_value sc_mouth(mrb_state *mrb, mrb_value self)
{
    (void)mrb;
    (void)self;
    const int open = stackchan_mouth();
    return open < 0 ? mrb_nil_value() : mrb_fixnum_value(open);
}

static mrb_value sc_taking(mrb_state *mrb, mrb_value self)
{
    (void)self;
    const int what = stackchan_taking();
    return what == 1 ? mrb_str_new_lit(mrb, "camera") : what == 2 ? mrb_str_new_lit(mrb, "record") : mrb_nil_value();
}

static mrb_value sc_touch(mrb_state *mrb, mrb_value self)
{
    (void)self;
    uint8_t level[3];
    if (!stackchan_touch(level)) return mrb_nil_value();
    const mrb_value v[3] = { mrb_fixnum_value(level[0]), mrb_fixnum_value(level[1]), mrb_fixnum_value(level[2]) };
    return mrb_ary_new_from_values(mrb, 3, v);
}

static mrb_value sc_screen(mrb_state *mrb, mrb_value self)
{
    (void)self;
    int x, y;
    if (!stackchan_screen(&x, &y)) return mrb_nil_value();
    return mrb_assoc_new(mrb, mrb_fixnum_value(x), mrb_fixnum_value(y));
}

static mrb_value sc_can_setup(mrb_state *mrb, mrb_value self)
{
    (void)mrb;
    (void)self;
    return mrb_bool_value(stackchan_can_setup());
}

static mrb_value sc_setup(mrb_state *mrb, mrb_value self)
{
    (void)self;
    stackchan_setup();
    mrb_raise(mrb, E_RUNTIME_ERROR, "this board has no setup mode");
    return mrb_nil_value();
}

// An angle, or nil for an axis that stays.
static bool angle(mrb_state *mrb, mrb_value v, double *out)
{
    if (mrb_nil_p(v) || mrb_undef_p(v)) return false;
    *out = (double)mrb_as_float(mrb, v);
    return true;
}

static void refused(mrb_state *mrb, const char *why, bool bad)
{
    if (why) mrb_raise(mrb, bad ? E_ARGUMENT_ERROR : E_RUNTIME_ERROR, why);
}

static mrb_value sc_look(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_sym names[3] = { mrb_intern_lit(mrb, "yaw"), mrb_intern_lit(mrb, "pitch"), mrb_intern_lit(mrb, "speed") };
    mrb_value v[3];
    const mrb_kwargs kw = { 3, 0, names, v, NULL };
    mrb_get_args(mrb, ":", &kw);
    double yaw, pitch;
    const bool has_yaw = angle(mrb, v[0], &yaw), has_pitch = angle(mrb, v[1], &pitch);
    const mrb_int speed = mrb_undef_p(v[2]) || mrb_nil_p(v[2]) ? 50 : mrb_as_int(mrb, v[2]);
    float to[2] = { 0 };
    bool bad;
    refused(mrb, stackchan_head_look(has_yaw ? &yaw : NULL, has_pitch ? &pitch : NULL,
                                     speed < 0 ? 0 : speed > 100 ? 100 : (int)speed, to, &bad), bad);
    const mrb_value a[2] = { isnan(to[0]) ? mrb_nil_value() : mrb_float_value(mrb, to[0]),
                             isnan(to[1]) ? mrb_nil_value() : mrb_float_value(mrb, to[1]) };
    return mrb_ary_new_from_values(mrb, 2, a);
}

static mrb_value sc_play(mrb_state *mrb, mrb_value self)
{
    mrb_value list;
    mrb_get_args(mrb, "A", &list);
    stackchan_key_t keys[16] = { 0 };
    const mrb_int n = RARRAY_LEN(list);
    if (n < 1 || n > 16) mrb_raise(mrb, E_ARGUMENT_ERROR, "1 to 16 places");
    for (mrb_int i = 0; i < n; i++) {
        const mrb_value k = mrb_ary_ref(mrb, list, i);
        if (!mrb_array_p(k) || RARRAY_LEN(k) != 3) mrb_raise(mrb, E_ARGUMENT_ERROR, "a place is [yaw, pitch, ms]");
        keys[i].has_yaw = angle(mrb, mrb_ary_ref(mrb, k, 0), &keys[i].yaw);
        keys[i].has_pitch = angle(mrb, mrb_ary_ref(mrb, k, 1), &keys[i].pitch);
        keys[i].ms = (int)mrb_as_int(mrb, mrb_ary_ref(mrb, k, 2));
    }
    bool bad;
    refused(mrb, stackchan_head_play(keys, (int)n, &bad), bad);
    return self;
}

void mrb_fmrb_stackchan_init(mrb_state *mrb)
{
    struct RClass *m = mrb_define_module(mrb, "StackChan");
    mrb_define_class_method(mrb, m, "serve", sc_serve, MRB_ARGS_NONE());
    mrb_define_class_method(mrb, m, "beat", sc_beat, MRB_ARGS_NONE());
    mrb_define_class_method(mrb, m, "request", sc_request, MRB_ARGS_NONE());
    mrb_define_class_method(mrb, m, "reply", sc_reply, MRB_ARGS_REQ(3));
    mrb_define_class_method(mrb, m, "face=", sc_set_face, MRB_ARGS_REQ(1));
    mrb_define_class_method(mrb, m, "showing=", sc_set_showing, MRB_ARGS_REQ(1));
    mrb_define_class_method(mrb, m, "status", sc_status, MRB_ARGS_NONE());
    mrb_define_class_method(mrb, m, "led", sc_led, MRB_ARGS_REQ(3));
    mrb_define_class_method(mrb, m, "text", sc_text, MRB_ARGS_REQ(1));
    mrb_define_const(mrb, m, "PICTURE", mrb_str_new_lit(mrb, SC_PICTURE_NAME));
    mrb_define_class_method(mrb, m, "speak", sc_speak, MRB_ARGS_NONE());
    mrb_define_class_method(mrb, m, "beep", sc_beep, MRB_ARGS_REQ(2));
    mrb_define_class_method(mrb, m, "volume=", sc_set_volume, MRB_ARGS_REQ(1));
    mrb_define_class_method(mrb, m, "mouth", sc_mouth, MRB_ARGS_NONE());
    mrb_define_class_method(mrb, m, "taking", sc_taking, MRB_ARGS_NONE());
    mrb_define_class_method(mrb, m, "touch", sc_touch, MRB_ARGS_NONE());
    mrb_define_class_method(mrb, m, "screen", sc_screen, MRB_ARGS_NONE());
    mrb_define_class_method(mrb, m, "setup?", sc_can_setup, MRB_ARGS_NONE());
    mrb_define_class_method(mrb, m, "setup", sc_setup, MRB_ARGS_NONE());
    mrb_define_class_method(mrb, m, "look", sc_look, MRB_ARGS_KEY(3, 0));
    mrb_define_class_method(mrb, m, "play", sc_play, MRB_ARGS_REQ(1));
}
