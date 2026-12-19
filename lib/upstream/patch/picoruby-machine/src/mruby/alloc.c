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
 * A request the heap cannot satisfy goes to fmrb_est_grow_mruby, which may
 * add a page to the heap (est_add_region) once mruby's collector has had its
 * go (doc/vm_mem_pages).
 *
 * Also here, for the fmrb runtime: mrb_get_estalloc_stats and
 * mrb_get_estalloc_usage (a given VM's figures, read from any task) and
 * picorb_abi_mrb_state_size (the rake/CMake sizeof(mrb_state) check), and
 * the trim of the method tables after mrb_open (trim_method_tables) and after
 * a gem initialized on demand (mrb_fmrb_trim_method_tables).
 *
 * Whole-file copy: refresh it when the picoruby submodule moves.
 */
#include "mruby.h"
#include "mruby/presym.h"
#include "mruby/hash.h"
#include "mruby/class.h"
#include "mruby/gc.h"
#include "mruby/internal.h"
#include "../../lib/estalloc/estalloc.h"

extern void* fmrb_get_current_est(void);
extern void  fmrb_set_current_est(void*);
/* family-mruby: the heap could not satisfy a request. Returns nonzero when
 * it added memory to the heap (a page of the app's pool, doc/vm_mem_pages);
 * zero leaves the failure to mruby, which collects and asks again. Provided
 * by the fmrb runtime (main/app/fmrb_app_grow.c). */
extern int fmrb_est_grow_mruby(void *est, const void *ptr, size_t size);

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
  void *p = est_realloc(est, ptr, size);
  if (p == NULL && fmrb_est_grow_mruby(est, ptr, size)) {
    p = est_realloc(est, ptr, size);
  }
  return p;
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

/* family-mruby: trim the method tables to their size once the gems are in.
 * mruby grows a class's method table by doubling (8, 16, 32 ...) and never
 * gives the rest back, so a freshly opened VM carries about a third of its
 * method table entries unused (Retro: ~20 KB of the 512,000-byte pool,
 * doc/picoruby_sync/report/y4f.md). Lookups scan only `size` entries, and
 * adding a method later grows the table again from its size as before, so
 * nothing but the pool use changes. Read-only (ROM) tables are left alone;
 * a module's table shared by its include classes is trimmed once, through
 * the module. Walks the heap without collecting (no GC time is added to
 * opening a VM). Drop this when upstream mruby compacts the tables itself. */
static int
trim_method_tables(mrb_state *mrb, struct RBasic *obj, void *ud)
{
  (void)mrb; (void)ud;
  if (obj->tt != MRB_TT_CLASS && obj->tt != MRB_TT_MODULE && obj->tt != MRB_TT_SCLASS) {
    return MRB_EACH_OBJ_OK;
  }
  for (mrb_mt_tbl *t = ((struct RClass*)obj)->mt; t; t = t->next) {
    const int flags = MRB_MT_READONLY_BIT | MRB_MT_FROZEN_BIT;
    if (t->alloc & MRB_MT_READONLY_BIT) continue;
    int alloc = t->alloc & ~flags;
    if (t->size <= 0 || alloc <= t->size) continue;
    /* the allocator itself, not mrb_realloc: a failed call must not start
       a GC in the middle of this walk (a shrink does not fail in estalloc) */
    mrb_mt_entry *p = (mrb_mt_entry*)mrb_basic_alloc_func(t->ptr, sizeof(mrb_mt_entry) * t->size);
    if (p == NULL) continue;        /* keep the larger table */
    t->ptr = p;
    t->alloc = (t->alloc & flags) | t->size;
  }
  return MRB_EACH_OBJ_OK;
}

mrb_state *
mrb_open_with_custom_alloc(void *mem, size_t bytes)
{
  ESTALLOC *est = est_init(mem, bytes);
  if (est == NULL) {
    return NULL;
  }
  fmrb_set_current_est(est);
  mrb_state *mrb = mrb_open();
  if (mrb) {
    mrb_gc_each_live_object(mrb, trim_method_tables, NULL);
  }
  return mrb;
}

/* family-mruby: the same trim in a VM that has run, after it initialized a
 * gem on demand (doc/lazy_gem_init: picoruby-fmrb-app's src/lazy_mrblib.c).
 * Walks the live objects of the heap as above; safe during an incremental
 * GC (an object the sweep has not reached yet is told dead from live). */
void
mrb_fmrb_trim_method_tables(mrb_state *mrb)
{
  mrb_gc_each_live_object(mrb, trim_method_tables, NULL);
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
