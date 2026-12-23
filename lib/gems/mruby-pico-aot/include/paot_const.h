/*
 * mruby-pico-aot: what the compiler asks about a constant it does not see in
 * the file. Shared by the compiler (which has no mruby) and the binding.
 */
#ifndef PAOT_CONST_H
#define PAOT_CONST_H

#include <stdbool.h>
#include <stdint.h>

/* The constants that the file does not define in the method's own class: where
 * their values come from (a running mruby: paot_vm_consts; a text on the
 * PC: tools/paotc --consts). Asked while compiling, so it must
 * neither run Ruby nor raise. */
typedef struct { bool is_float; int64_t i; double f; } paot_number;

typedef enum {
    PAOT_CONST_OK,
    PAOT_CONST_NONE,             /* no such constant, or not yet */
    PAOT_CONST_NO_CLASS,         /* scopes[0] or an outer one does not exist: what it has is not known */
    PAOT_CONST_OTHER             /* neither a number nor an array */
} paot_const_status;

typedef struct {
    paot_number v;
    const void *array;           /* not NULL: an array, of n elements for `at` */
    int32_t n;
} paot_const_value;

typedef struct {
    /* `path` ("X", "Mod::X", "::X") as Ruby finds it in a method whose class
     * bodies are scopes[0] (the innermost; "Object" outside of any) .. n - 1 */
    paot_const_status (*find)(void *ud, const char *const *scopes, int32_t n, const char *path, paot_const_value *out);
    bool (*at)(void *ud, const void *array, int32_t i, paot_number *out);   /* false: not a number */
    void *ud;
    bool ran;                    /* the file has been run: its own constants are there too */
} paot_consts;

/* The constants of a running mruby as they are now, for paot_make on the
 * thread that runs it. Loads no autoload, calls no const_missing, allocates
 * nothing in the VM. src/paot_const.c */
struct mrb_state;
void paot_vm_consts(struct mrb_state *mrb, bool ran, paot_consts *out);

#endif
