/*
 * mruby-pico-aot: the compiler, as a library.
 *
 * Ruby source in, a unit of checked methods in IR out; then a backend. The
 * same code runs as the PC command and on the board, so:
 *  - all memory comes from paot_alloc and goes back with paot_unit_free
 *    (Prism's own comes from Prism's allocator hooks),
 *  - the tree is walked to a fixed depth (PAOT_MAX_DEPTH nodes), a deeper
 *    method is refused,
 *  - no function has a frame of more than 256 bytes on a 32-bit CPU.
 */
#ifndef PAOT_H
#define PAOT_H

#include <stddef.h>
#include <stdint.h>

#include "paot_const.h"

typedef struct {
    /* realloc(): p NULL allocates, n 0 frees; NULL when out of memory */
    void *(*fn)(void *ud, void *p, size_t n);
    void *ud;
} paot_alloc;

typedef struct paot_unit paot_unit;

typedef struct {
    int32_t line;
    const char *method;          /* "Ship#step", or NULL */
    const char *text;
} paot_note;

typedef enum {
    PAOT_C_OK,                   /* compiled; paot_unit_notes() lists what was refused */
    PAOT_C_SYNTAX,               /* not Ruby: the notes are Prism's errors */
    PAOT_C_NOMEM                 /* *out is NULL */
} paot_status;

enum {
    PAOT_NO_OPT = 1,             /* paot_compile: leave every check where it is written */
    PAOT_FEW_REGS = 2,           /* for tests of a machine code backend: three registers, */
    PAOT_FAR = 4                 /* and branches that take the form for long distances */
};

paot_status paot_compile(const paot_alloc *a, const uint8_t *src, size_t len, unsigned flags, paot_unit **out);
/* The same; consts may be NULL, and so may parsed: it is called when Prism has read the file */
paot_status paot_compile_with(const paot_alloc *a, const uint8_t *src, size_t len, unsigned flags,
                              const paot_consts *consts, void (*parsed)(void *ud), void *ud, paot_unit **out);

/* Methods that were compiled */
int32_t paot_unit_methods(const paot_unit *u);
/* What was refused, one note per method, in the order of the file */
const paot_note *paot_unit_notes(const paot_unit *u, int32_t *n);

typedef void (*paot_write)(void *ud, const char *p, size_t n);

/* The C backend. `symbol` is the name of the paot_unit_desc it defines. */
void paot_emit_c(const paot_unit *u, const char *symbol, paot_write w, void *ud);
/* The IR as text, for people working on a backend */
void paot_emit_ir(const paot_unit *u, paot_write w, void *ud);

/* Machine code for the RV32IMF of the ESP32-P4, without another compiler: what
 * follows the head of a compiled file (paot_bind.h), in front of it nrelocs,
 * image_size and unit. Methods it cannot make are refused with a note like the
 * others and are not in it. Changes the unit: call paot_emit_c first. */
paot_status paot_emit_rv32(paot_unit *u, unsigned flags, paot_write w, void *ud);
/* The same for the Xtensa LX7 of the ESP32-S3. The first word of the image is
 * the size of the code: pointers below it are to code, the others to data */
paot_status paot_emit_xtensa(paot_unit *u, unsigned flags, paot_write w, void *ud);
/* The k-th compiled method and what one of these made of it: bytes of code,
 * and of stack with the methods it calls. NULL when it was refused */
const char *paot_unit_method(const paot_unit *u, int32_t k, int32_t *code, int32_t *stack);

void paot_unit_free(paot_unit *u);

#endif
