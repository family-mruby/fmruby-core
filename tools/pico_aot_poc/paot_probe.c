/*
 * PaotProbe -- the M0 measurements of doc/pico_aot. Not for a release: load()
 * runs whatever bytes it is given. tools/pico_aot_poc/apply.rb puts this file
 * next to fft_binding.c and takes it away again.
 */
#include <stddef.h>
#include <string.h>

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/string.h>

#include "esp_cache.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "paot_kernels.h"

_Static_assert(sizeof(mrb_value) == sizeof(paot_val), "mrb_value size");
_Static_assert(offsetof(mrb_value, value) == 0, "mrb_value value");
_Static_assert(offsetof(mrb_value, tt) == offsetof(paot_val, tt), "mrb_value tt");

#define LINE 128
static uint8_t *s_blob;
static size_t s_size;
static volatile int32_t s_stop;

static const paot_fn s_flash[PAOT_FN_COUNT] = {
    paot_nop, paot_advance, paot_fft_raw, paot_fft_ary
};

static paot_fn pick(mrb_state *mrb, mrb_bool blob, int fn)
{
    if (!blob) return s_flash[fn];
    if (!s_blob) mrb_raise(mrb, E_RUNTIME_ERROR, "no blob");
    return (paot_fn)(s_blob + ((const uint32_t *)s_blob)[fn]);
}

/* Write the code back to PSRAM, then drop what the instruction side holds. */
static int sync_code(void)
{
    int e = esp_cache_msync(s_blob, s_size, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
    int f = esp_cache_msync(s_blob, s_size,
                            ESP_CACHE_MSYNC_FLAG_DIR_M2C | ESP_CACHE_MSYNC_FLAG_TYPE_INST);
    return e ? e : f;
}

/* load(bytes) -> [address, bytes, msync result, us] */
static mrb_value probe_load(mrb_state *mrb, mrb_value self)
{
    char *p; mrb_int len;
    mrb_get_args(mrb, "s", &p, &len);
    heap_caps_free(s_blob);
    s_size = ((size_t)len + LINE - 1) & ~(size_t)(LINE - 1);
    s_blob = heap_caps_aligned_alloc(LINE, s_size, MALLOC_CAP_SPIRAM);
    if (!s_blob) mrb_raise(mrb, E_RUNTIME_ERROR, "no memory");
    int64_t t0 = esp_timer_get_time();
    memset(s_blob, 0, s_size);
    memcpy(s_blob, p, (size_t)len);
    int e = sync_code();
    int64_t t1 = esp_timer_get_time();
    mrb_value r = mrb_ary_new(mrb);
    mrb_ary_push(mrb, r, mrb_int_value(mrb, (mrb_int)(uintptr_t)s_blob));
    mrb_ary_push(mrb, r, mrb_int_value(mrb, (mrb_int)s_size));
    mrb_ary_push(mrb, r, mrb_int_value(mrb, e));
    mrb_ary_push(mrb, r, mrb_int_value(mrb, (mrb_int)(t1 - t0)));
    return r;
}

static mrb_value probe_unload(mrb_state *mrb, mrb_value self)
{
    heap_caps_free(s_blob);
    s_blob = NULL;
    return mrb_nil_value();
}

/* nop(blob): one call with nothing in it */
static mrb_value probe_nop(mrb_state *mrb, mrb_value self)
{
    mrb_bool blob;
    mrb_get_args(mrb, "b", &blob);
    paot_args a;
    return mrb_int_value(mrb, pick(mrb, blob, PAOT_FN_NOP)(&a));
}

static paot_ary take(mrb_state *mrb, mrb_value v, mrb_bool writes)
{
    if (!mrb_array_p(v)) mrb_raise(mrb, E_TYPE_ERROR, "Array");
    if (writes) mrb_ary_modify(mrb, mrb_ary_ptr(v));
    paot_ary r = { (paot_val *)RARRAY_PTR(v), (int32_t)RARRAY_LEN(v) };
    return r;
}

static mrb_value fail(mrb_state *mrb, int32_t e)
{
    static const char *const why[] = { "ok", "range", "type", "overflow", "stopped" };
    mrb_raisef(mrb, E_RANGE_ERROR, "native: %s", why[e]);
    return mrb_nil_value();
}

/* advance(blob, pos, vel, n) -> moved, as the plan's example */
static mrb_value probe_advance(mrb_state *mrb, mrb_value self)
{
    mrb_bool blob; mrb_value pos, vel; mrb_int n;
    mrb_get_args(mrb, "booi", &blob, &pos, &vel, &n);
    paot_args a;
    a.stop = &s_stop; a.int_tt = MRB_TT_INTEGER; a.n = (int32_t)n;
    a.ary[0] = take(mrb, pos, TRUE);
    a.ary[1] = take(mrb, vel, FALSE);
    int32_t e = pick(mrb, blob, PAOT_FN_ADVANCE)(&a);
    return e ? fail(mrb, e) : mrb_int_value(mrb, a.result);
}

/* fft(blob, checked, [re, im, cos, sin, window, rev, samples], n, iters, cold)
 * -> microseconds. The unchecked one runs on int32 copies in PSRAM and copies
 * re and im back. cold: the caches are emptied first. */
static mrb_value probe_fft(mrb_state *mrb, mrb_value self)
{
    mrb_bool blob, checked, cold; mrb_value set; mrb_int n, iters;
    mrb_get_args(mrb, "bbAiib", &blob, &checked, &set, &n, &iters, &cold);
    if (RARRAY_LEN(set) != 7) mrb_raise(mrb, E_ARGUMENT_ERROR, "7 arrays");
    paot_args a;
    a.stop = &s_stop; a.int_tt = MRB_TT_INTEGER; a.n = (int32_t)n;
    int32_t *buf = NULL;
    for (int i = 0; i < 7; i++) {
        a.ary[i] = take(mrb, RARRAY_PTR(set)[i], i < 2);
    }
    if (!checked) {
        buf = heap_caps_malloc(sizeof(int32_t) * 7 * (size_t)n, MALLOC_CAP_SPIRAM);
        if (!buf) mrb_raise(mrb, E_RUNTIME_ERROR, "no memory");
        for (int i = 0; i < 7; i++) {
            a.raw[i] = buf + i * n;
            for (int j = 0; j < n && j < a.ary[i].len; j++) a.raw[i][j] = a.ary[i].p[j].lo;
        }
    }
    paot_fn f = pick(mrb, blob, checked ? PAOT_FN_FFT_ARY : PAOT_FN_FFT_RAW);
    if (cold) {
        size_t big = 512 * 1024;
        uint8_t *w = heap_caps_malloc(big, MALLOC_CAP_SPIRAM);
        if (w) {
            memset(w, 1, big);
            volatile uint32_t s = 0;
            for (size_t i = 0; i < big; i += 32) s += w[i];
            heap_caps_free(w);
        }
        if (s_blob) sync_code();
    }
    int32_t e = 0;
    int64_t t0 = esp_timer_get_time();
    for (mrb_int i = 0; i < iters && !e; i++) e = f(&a);
    int64_t t1 = esp_timer_get_time();
    if (buf) {
        for (int i = 0; i < 2; i++)
            for (int j = 0; j < n; j++) {
                a.ary[i].p[j].lo = a.raw[i][j];
                a.ary[i].p[j].hi = a.raw[i][j] >> 31;
                a.ary[i].p[j].tt = MRB_TT_INTEGER;
            }
        heap_caps_free(buf);
    }
    return e ? fail(mrb, e) : mrb_int_value(mrb, (mrb_int)(t1 - t0));
}

static mrb_value probe_stop(mrb_state *mrb, mrb_value self)
{
    mrb_bool on;
    mrb_get_args(mrb, "b", &on);
    s_stop = on;
    return mrb_nil_value();
}

void paot_probe_init(mrb_state *mrb)
{
    struct RClass *m = mrb_define_module(mrb, "PaotProbe");
    mrb_define_module_function(mrb, m, "load", probe_load, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, m, "unload", probe_unload, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, m, "nop", probe_nop, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, m, "advance", probe_advance, MRB_ARGS_REQ(4));
    mrb_define_module_function(mrb, m, "fft", probe_fft, MRB_ARGS_REQ(6));
    mrb_define_module_function(mrb, m, "stop", probe_stop, MRB_ARGS_REQ(1));
}
