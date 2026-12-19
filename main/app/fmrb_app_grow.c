// Growing a running app's VM pool by a page (doc/vm_mem_pages P2): what the
// estalloc allocators of the mruby VM (picoruby-machine's alloc.c) and of the
// Spinel runtime (fmrb_spinel_host.c) call when their heap cannot satisfy a
// request.

#include "fmrb_app_internal.h"

static const char *TAG = "fmrb_app";

// Family mruby's addition to estalloc (lib/upstream/patch/picoruby-machine/
// lib/estalloc/estalloc.c); not in upstream's header.
extern int est_add_region(ESTALLOC *est, void *ptr, unsigned int size);

#ifdef FMRB_MEM_PAGED_APP_POOLS
// A region costs its header and a sentinel (a few dozen bytes); a request
// larger than what a page then holds is not helped by one.
#define GROW_REQUEST_MAX (FMRB_MEM_PAGE_SIZE - 256)
#endif

int fmrb_est_grow(void *est, size_t size)
{
#ifdef FMRB_MEM_PAGED_APP_POOLS
    fmrb_app_task_context_t *ctx = fmrb_current();
    // Only a user app's own VM: the kernel, the desktop and the editor run on
    // pools of their own, and a Spinel gem's instance on the app's task has
    // an estalloc heap that is not ctx->est.
    if (!ctx || ctx->type != APP_TYPE_USER_APP || ctx->est != est || size > GROW_REQUEST_MAX) {
        return 0;
    }
    // The slot lock guards the page table. The app's task does not hold it
    // while its VM allocates, but a bounded wait makes a mistake there a
    // refused page (the VM's NoMemoryError) rather than a task that hangs.
    if (!fmrb_semaphore_take(g_ctx_lock, FMRB_MS_TO_TICKS(1000))) {
        FMRB_LOGE(TAG, "[%s] VM pool: no page (the slot lock was busy)", ctx->app_name);
        return 0;
    }
    size_t page_size = 0;
    void *page = fmrb_mempool_grow(ctx->mempool_id, &page_size);
    fmrb_semaphore_give(g_ctx_lock);
    if (!page) {
        return 0;
    }
    if (est_add_region((ESTALLOC *)est, page, (unsigned int)page_size) != 0) {
        // Not expected (pages are aligned and large); the page stays with the
        // pool until it is given back.
        FMRB_LOGE(TAG, "[%s] VM pool: page %p was not added", ctx->app_name, page);
        return 0;
    }
    return 1;
#else
    (void)est;
    (void)size;
    return 0;
#endif
}

// The mruby VM's allocator failed a request (alloc.c, mrb_basic_alloc_func).
// mruby answers a failure by collecting and asking again with the same
// pointer and size, when it can collect (mrb_realloc_simple in its gc.c):
// the first failure is left to the collector, and a page is added only when
// the same request fails after it. When mruby will not collect -- during its
// own mark or sweep, with GC disabled, while it iterates the heap, before it
// has a heap -- a page is added at once, since nothing else will free memory
// before the request is given up.
int fmrb_est_grow_mruby(void *est, const void *ptr, size_t size)
{
#ifdef FMRB_MEM_PAGED_APP_POOLS
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (!ctx || ctx->est != est || !ctx->mrb) {
        return fmrb_est_grow(est, size);
    }
    const mrb_state *mrb = ctx->mrb;
    const bool will_collect = mrb->gc.heaps && !mrb->gc.collecting &&
                              !mrb->gc.disabled && !mrb->gc.iterating;
    if (will_collect && (ctx->grow_wait_ptr != ptr || ctx->grow_wait_size != size)) {
        ctx->grow_wait_ptr = ptr;
        ctx->grow_wait_size = size;
        return 0;
    }
    ctx->grow_wait_ptr = NULL;
    ctx->grow_wait_size = 0;
    return fmrb_est_grow(est, size);
#else
    (void)est;
    (void)ptr;
    (void)size;
    return 0;
#endif
}
