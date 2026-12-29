/*
 * StackChan: the app's side of the robot's HTTP API (doc/stackchan/plan.md
 * 4.3), through main/drivers/stackchan. Only the StackChan's firmware has it.
 *
 *   StackChan.serve                      this app answers from now on
 *   StackChan.beat                       every on_update: alive
 *   id, path, body = StackChan.request   nil when there is none
 *   StackChan.reply(id, 200, json)       false when nobody waits any more
 *   StackChan.face = "happy"             what GET /status says
 *
 * An app that calls serve and then says nothing for 30 seconds has the board
 * restarted under it.
 */
#include <mruby.h>
#include <mruby/array.h>
#include <mruby/string.h>

#include "fmrb_stackchan.h"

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

void mrb_fmrb_stackchan_init(mrb_state *mrb)
{
    struct RClass *m = mrb_define_module(mrb, "StackChan");
    mrb_define_class_method(mrb, m, "serve", sc_serve, MRB_ARGS_NONE());
    mrb_define_class_method(mrb, m, "beat", sc_beat, MRB_ARGS_NONE());
    mrb_define_class_method(mrb, m, "request", sc_request, MRB_ARGS_NONE());
    mrb_define_class_method(mrb, m, "reply", sc_reply, MRB_ARGS_REQ(3));
    mrb_define_class_method(mrb, m, "face=", sc_set_face, MRB_ARGS_REQ(1));
}
