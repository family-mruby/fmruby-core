/* The constants of a running mruby for the compiler (paot_const.h): the walk of
 * mrb_vm_const_get, without what it can set off. */
#include <string.h>

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/internal.h>
#include <mruby/variable.h>

#include "paot_const.h"

/* One table. An autoload that is pending is not there yet */
static bool at_class(mrb_state *mrb, struct RClass *c, mrb_sym s, mrb_value *v)
{
    return mrb_const_lookup_at(mrb, c, s, v, FALSE) && !mrb_autoload_p(*v);
}

static struct RClass *as_class(mrb_value v)
{
    enum mrb_vtype t = mrb_type(v);
    return t == MRB_TT_CLASS || t == MRB_TT_MODULE ? mrb_class_ptr(v) : NULL;
}

/* The next name of a path; 0: no symbol of the VM, so no constant either */
static mrb_sym next_name(mrb_state *mrb, const char **path)
{
    const char *end = strstr(*path, "::");
    size_t n = end ? (size_t)(end - *path) : strlen(*path);
    mrb_sym s = n ? mrb_intern_check(mrb, *path, n) : 0;
    *path = end ? end + 2 : *path + n;
    return s;
}

/* A class body by the names around it: "Game::Ship" */
static struct RClass *scope_class(mrb_state *mrb, const char *name)
{
    struct RClass *c = mrb->object_class;
    do {
        mrb_value v;
        mrb_sym s = next_name(mrb, &name);
        if (!s || !at_class(mrb, c, s, &v)) return NULL;
        c = as_class(v);
    } while (c && *name);
    return c;
}

static bool in_ancestors(mrb_state *mrb, struct RClass *c, mrb_sym s, mrb_value *v)
{
    for (; c; c = c->super)
        if (!MRB_FLAG_TEST(c, MRB_FL_CLASS_IS_PREPENDED) && at_class(mrb, c, s, v)) return true;
    return false;
}

static paot_const_status find(void *ud, const char *const *scopes, int32_t n, const char *path, paot_const_value *out)
{
    mrb_state *mrb = ud;
    mrb_value v = mrb_nil_value();
    if (path[0] == ':') {
        v = mrb_obj_value(mrb->object_class);
        path += 2;
    } else {
        struct RClass *inner = NULL;
        mrb_sym s = next_name(mrb, &path);
        bool found = false;
        for (int32_t i = 0; i < n && !found; i++) {
            struct RClass *c = scope_class(mrb, scopes[i]);
            if (!c) return PAOT_CONST_NO_CLASS;
            if (i == 0) inner = c;
            found = s && at_class(mrb, c, s, &v);
        }
        if (!s) return PAOT_CONST_NONE;
        found = found || in_ancestors(mrb, inner->super, s, &v);
        if (!found && inner->tt == MRB_TT_MODULE) found = in_ancestors(mrb, mrb->object_class, s, &v);
        if (!found) return PAOT_CONST_NONE;
    }
    while (*path) {
        struct RClass *c = as_class(v);
        mrb_sym s = next_name(mrb, &path);
        if (!c) return PAOT_CONST_OTHER;
        if (!s) return PAOT_CONST_NONE;
        v = mrb_const_get_noraise(mrb, c, s, FALSE);
        if (mrb_undef_p(v) || mrb_autoload_p(v)) return PAOT_CONST_NONE;
    }
    switch (mrb_type(v)) {
    case MRB_TT_INTEGER:
        out->v.i = mrb_integer(v);
        return PAOT_CONST_OK;
    case MRB_TT_FLOAT:
        out->v.is_float = true;
        out->v.f = mrb_float(v);
        return PAOT_CONST_OK;
    case MRB_TT_ARRAY:
        if (RARRAY_LEN(v) > INT32_MAX) return PAOT_CONST_OTHER;
        out->array = mrb_ary_ptr(v);
        out->n = (int32_t)RARRAY_LEN(v);
        return PAOT_CONST_OK;
    default:
        return PAOT_CONST_OTHER;
    }
}

static bool at(void *ud, const void *array, int32_t i, paot_number *out)
{
    (void)ud;
    mrb_value v = ARY_PTR((struct RArray *)(uintptr_t)array)[i];
    out->is_float = mrb_float_p(v);
    out->i = mrb_integer_p(v) ? mrb_integer(v) : 0;
    out->f = out->is_float ? mrb_float(v) : 0;
    return out->is_float || mrb_integer_p(v);
}

void paot_vm_consts(mrb_state *mrb, bool ran, paot_consts *out)
{
    *out = (paot_consts){ .find = find, .at = at, .ud = mrb, .ran = ran };
}
