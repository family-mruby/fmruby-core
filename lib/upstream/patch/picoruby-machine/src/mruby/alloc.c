/*
 * family-mruby: picoruby-machine's src/mruby/alloc.c (included by
 * src/machine.c when PICORB_ALLOC_ESTALLOC is defined) with one estalloc heap
 * per VM.
 *
 * Upstream (picoruby c86fc07b, 682d6b69) keeps one process-wide heap in
 * src/heap.c (picorb_heap_*) and lets every VM share it. Family mruby runs one
 * VM per app, each on its own FreeRTOS task with its own pool, so the heap is
 * the calling task's: fmrb_get_current_est / fmrb_set_current_est are provided
 * by the fmrb runtime (main/app/fmrb_app.c, per-task). The picorb_heap_*
 * functions of src/heap.c are left as upstream has them; nothing in Family
 * mruby's builds calls them (picoruby-uart and the rp2040 heap wrappers do).
 *
 * Also here, for the fmrb runtime: mrb_get_estalloc_stats and
 * mrb_get_estalloc_usage (a given VM's figures, read from any task) and
 * picorb_abi_mrb_state_size (the rake/CMake sizeof(mrb_state) check).
 *
 * Whole-file copy: refresh it when the picoruby submodule moves.
 */
#include "mruby.h"
#include "mruby/presym.h"
#include "mruby/hash.h"
#include "../../lib/estalloc/estalloc.h"

extern void* fmrb_get_current_est(void);
extern void  fmrb_set_current_est(void*);

void *
mrb_basic_alloc_func(void *ptr, size_t size)
{
  ESTALLOC *est = (ESTALLOC*)fmrb_get_current_est();
  if (size == 0) {
    /* `free(NULL)` should be no-op */
    est_free(est, ptr);
    return NULL;
  }
  /* `ralloc(NULL, size)` works as `malloc(size)` */
  return est_realloc(est, ptr, size);
}

mrb_value
mrb_alloc_statistics(mrb_state *mrb)
{
  ESTALLOC *est = (ESTALLOC*)fmrb_get_current_est();
  est_take_statistics(est);
  ESTALLOC_STAT *stat = &est->stat;
  mrb_value hash = mrb_hash_new_capa(mrb, 6);
  mrb_hash_set(mrb, hash, mrb_symbol_value(MRB_SYM(allocator)), mrb_symbol_value(MRB_SYM(ESTALLOC)));
  mrb_hash_set(mrb, hash, mrb_symbol_value(MRB_SYM(total)), mrb_int_value(mrb, stat->total));
  mrb_hash_set(mrb, hash, mrb_symbol_value(MRB_SYM(used)), mrb_int_value(mrb, stat->used));
  mrb_hash_set(mrb, hash, mrb_symbol_value(MRB_SYM(free)), mrb_int_value(mrb, stat->free));
  mrb_hash_set(mrb, hash, mrb_symbol_value(mrb_intern_lit(mrb, "max_free")), mrb_int_value(mrb, stat->max_free));
  mrb_hash_set(mrb, hash, mrb_symbol_value(MRB_SYM(frag)), mrb_int_value(mrb, stat->frag));
  return hash;
}

mrb_state *
mrb_open_with_custom_alloc(void *mem, size_t bytes)
{
  ESTALLOC *est = est_init(mem, bytes);
  if (est == NULL) {
    return NULL;
  }
  fmrb_set_current_est(est);
  return mrb_open();
}

void
mrb_alloc_set_critical_section(void (*enter)(void), void (*exit_func)(void))
{
  ESTALLOC *est = (ESTALLOC*)fmrb_get_current_est();
  if (est) {
    est_set_critical_section(est, enter, exit_func);
  }
}

/* family-mruby: read stats from an explicit est pointer (per-VM monitoring;
 * the caller passes the VM's own est, so this works regardless of which task
 * is current). */
int
mrb_get_estalloc_stats(void* est_ptr, size_t* total, size_t* used, size_t* free_out, int32_t* frag)
{
  if (!est_ptr || !total || !used || !free_out || !frag) {
    return -1;
  }

  ESTALLOC *est = (ESTALLOC*)est_ptr;
  est_take_statistics(est);
  ESTALLOC_STAT *stat = &est->stat;

  *total = stat->total;
  *used = stat->used;
  *free_out = stat->free;
  *frag = stat->frag;

  return 0;
}

/* family-mruby: the figures estalloc keeps on its allocation paths (see
 * est_take_usage in lib/upstream/patch/picoruby-machine/lib/estalloc/estalloc.c).
 * The largest free block is what tells a full pool from a fragmented one. */
extern void est_take_usage(ESTALLOC *est, uint32_t *peak, uint32_t *largest,
                           uint32_t *last_fail, uint32_t *fails);

int
mrb_get_estalloc_usage(void* est_ptr, size_t* peak, size_t* largest_free,
                       size_t* last_fail, size_t* fails)
{
  if (!est_ptr || !peak || !largest_free || !last_fail || !fails) {
    return -1;
  }
  uint32_t p, l, f, n;
  est_take_usage((ESTALLOC *)est_ptr, &p, &l, &f, &n);
  *peak = p;
  *largest_free = l;
  *last_fail = f;
  *fails = n;
  return 0;
}

/* ABI guard: size of mrb_state as compiled into the rake-built libmruby.
 * The CMake side (fmrb_app_init) compares this against its own
 * sizeof(mrb_state). Every layout-affecting MRB_* define (boxing, profiles,
 * caches, task scheduler) must match across the two build systems, or struct
 * offsets shift and the VM is corrupted at runtime; see
 * components/picoruby-esp32/mruby_abi_defines.cmake. */
size_t
picorb_abi_mrb_state_size(void)
{
  return sizeof(mrb_state);
}
