/* Shared by the files of the binding */
#ifndef PAOT_BIND_INT_H
#define PAOT_BIND_INT_H

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/data.h>
#include <mruby/error.h>
#include <mruby/proc.h>
#include <mruby/string.h>
#include <mruby/variable.h>

#include "paot_bind.h"

typedef struct paot_state paot_state;

typedef struct {
    const paot_class_desc *d;
    struct RClass *cls;          /* NULL: not there */
    mrb_sym *iv;                 /* the names of d->ivars */
} paot_class;

typedef struct {
    paot_state *u;
    const paot_class *k;
    const paot_method_desc *d;
    uint16_t *used;              /* the ivars it uses, as indexes; nused of them */
    int32_t nused;
    bool writes_iv;              /* a numeric one */
    bool in;                     /* put in, and not put back for good */
    mrb_sym mid;
    mrb_method_t ruby;           /* the method as it was */
    mrb_method_t native;
    int64_t us;
    uint32_t calls;
} paot_bound;

/* One attached unit. A native method calls nothing in mruby, so there is one
 * set of slots for all calls, which keeps them off the C stack. */
struct paot_state {
    const paot_unit_desc *d;
    paot_port port;
    void *code;                  /* what a blob was copied to */
    paot_class *classes;
    paot_bound *bounds;
    int32_t nbounds;
    paot_ctx ctx;
    paot_slot *args, *old;
    mrb_value *ivv;              /* the ivars' values, for arrays and Strings */
    char text[200];
};

/* The code block, if any, is given to the state even when this raises. */
int paot_attach_code(mrb_state *mrb, const paot_unit_desc *unit, const paot_port *port, void *code);

/* The relocations with the image after them, as in a compiled file; not looked at */
paot_blob_error paot_load_code(mrb_state *mrb, const void *relocs, uint32_t nrelocs,
                               uint32_t image_size, uint32_t unit, uint32_t text, const paot_port *port, int *replaced);

/* Is b's method what a call finds now? */
bool paot_is_in(mrb_state *mrb, const paot_bound *b);
void paot_put_method(mrb_state *mrb, const paot_bound *b, bool native);

void paot_log(paot_state *u, const char *a, const char *b, const char *c, const char *d);

/* The class of an error's exception, always one that exists */
struct RClass *paot_exception(mrb_state *mrb, paot_err e);

/* Called with the slots loaded and nothing un-shared: runs both, compares,
 * and gives what Ruby gave. False: no memory, nothing was run. */
bool paot_verify(mrb_state *mrb, paot_bound *b, mrb_value self, const mrb_value *argv, mrb_value *result);

static inline paot_val *paot_vals(mrb_value *v) { return (paot_val *)(void *)v; }

#endif
