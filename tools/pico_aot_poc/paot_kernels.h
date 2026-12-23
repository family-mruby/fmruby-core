/*
 * M0 probe of doc/pico_aot: the functions a compiler would have produced,
 * written by hand. The same source is linked into the firmware (flash) and
 * built as a position-independent blob that is copied into PSRAM.
 */
#pragma once
#include <stdint.h>

/* mrb_value under MRB_NO_BOXING + MRB_INT64 on a 32-bit CPU; the binding
 * asserts that it still has this shape. */
typedef struct {
    int32_t lo;
    int32_t hi;
    int32_t tt;
    int32_t pad;
} paot_val;

enum { PAOT_OK = 0, PAOT_RANGE, PAOT_TYPE, PAOT_OVERFLOW, PAOT_STOPPED };

typedef struct {
    paot_val *p;
    int32_t len;
} paot_ary;

typedef struct {
    const volatile int32_t *stop;
    int32_t int_tt;              /* MRB_TT_INTEGER */
    int32_t n;
    int32_t result;
    paot_ary ary[7];             /* checked arrays of mrb_value */
    int32_t *raw[7];             /* plain int32 buffers */
} paot_args;

typedef int32_t (*paot_fn)(paot_args *);

enum { PAOT_FN_NOP, PAOT_FN_ADVANCE, PAOT_FN_FFT_RAW, PAOT_FN_FFT_ARY, PAOT_FN_COUNT };

int32_t paot_nop(paot_args *a);
int32_t paot_advance(paot_args *a);
int32_t paot_fft_raw(paot_args *a);
int32_t paot_fft_ary(paot_args *a);
