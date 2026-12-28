/*
 * A C library that is added to Family mruby later, as a gem: what the library
 * sees (doc/native_lib/plan.md). Needs nothing but the C language's own
 * headers; the library knows nothing of mruby.
 *
 * A library is a few wrapper functions of type fmrb_nlib_fn and one list of
 * them, made with FMRB_NLIB_FUNCS. tools/native_lib/fnl.rb compiles it with
 * the library's own C files to one .fnl file per CPU; NativeLib.open reads it
 * and NativeLib#call calls a function by its name.
 *
 *   static const char *add(const fmrb_nlib_value_t *a, fmrb_nlib_value_t *r)
 *   {
 *       r->i = a[0].i + a[1].i;
 *       return NULL;
 *   }
 *   FMRB_NLIB_FUNCS = { { "add", "ii>i", add } };
 *
 * Rules:
 * - No variables that are written (.data, .bss): one copy of the code serves
 *   every app that has the library open. State goes into memory from malloc,
 *   passed around as a handle.
 * - malloc, calloc and free are there (they call the table below); the memory
 *   is the calling app's. What is left when the app closes the library is
 *   freed then, without calling the library.
 * - What an argument points to is valid until the function returns, and is
 *   only read.
 * - Nothing runs beside the call in that app: keep it short, or ask
 *   fmrb_nlib_host->stop() now and then and return when it says so.
 */
#ifndef FMRB_NLIB_H
#define FMRB_NLIB_H

#include <stddef.h>
#include <stdint.h>

/* The version of everything in this file. A .fnl made with another one is
 * refused. */
#define FMRB_NLIB_API 1

/* What the firmware gives. Do not keep it: use fmrb_nlib_host. */
typedef struct {
    uint32_t version;                   /* FMRB_NLIB_API */
    uint32_t size;                      /* of this struct */
    void *(*alloc)(size_t size);        /* 8-byte aligned; NULL: the app's memory is full */
    void (*free)(void *p);
    void (*log)(const char *text);
    int64_t (*now_us)(void);
    int (*stop)(void);                  /* not 0: the app has been told to end */
} fmrb_nlib_host_t;

/* Set when the library is loaded (the linker script has its place) */
extern const fmrb_nlib_host_t *const fmrb_nlib_host;

/* An argument or a result; which member counts is said by the types below. */
typedef union {
    int64_t i;
    double f;
    struct {
        const uint8_t *p;
        size_t n;
    } s;
    void *h;
} fmrb_nlib_value_t;

/* NULL: done, *r is the result. Otherwise what went wrong, a string constant
 * of the library: the app gets it as NativeLib::Error. *r begins as zeros. */
typedef const char *(*fmrb_nlib_fn)(const fmrb_nlib_value_t *a, fmrb_nlib_value_t *r);

/* types: the arguments, '>', the result. Up to FMRB_NLIB_ARGS arguments.
 *
 *   i   Integer (int64_t)
 *   f   Float (an Integer is taken too)
 *   s   String: its bytes, not ended by a 0
 *   S   String or nil (p is NULL)
 *   h0  a handle of kind 0 (0 to 9). To the app it is a number; the library
 *       gets the pointer it returned, and never one that is of another kind,
 *       of another opened library or gone
 *   x0  the same, and gone from now on: for the function that frees it
 *
 * The result is one of v (nil), i, f, s and h0. For s, p is memory from
 * malloc, which the firmware copies and frees, or NULL for nil. */
typedef struct {
    const char *name;
    const char *types;
    fmrb_nlib_fn fn;
} fmrb_nlib_func_t;

#define FMRB_NLIB_ARGS 8
#define FMRB_NLIB_NAME_MAX 31
#define FMRB_NLIB_FUNCS_MAX 64

#define FMRB_NLIB_FUNCS \
    extern const fmrb_nlib_func_t fmrb_nlib_funcs[]; \
    __attribute__((used, section(".rodata.fmrb_nlib_funcs"))) const fmrb_nlib_func_t fmrb_nlib_funcs[]

#endif
