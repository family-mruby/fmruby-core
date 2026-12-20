#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "fmrb_mem_config.h"

#ifdef __cplusplus
extern "C" {
#endif

// Pool statistics structure
typedef struct {
    size_t total_size;
    size_t used_size;
    size_t free_size;
    int32_t used_blocks;
    int32_t free_blocks;
    size_t largest_free;   // biggest single free block: what one malloc can get
} fmrb_pool_stats_t;

// Memory pool management functions
void* fmrb_get_mempool_ptr(int32_t id);
size_t fmrb_get_mempool_size(int32_t id);
void* fmrb_get_mempool_app_ptr(int32_t no);

/**
 * @brief Make sure a pool has memory behind it.
 *
 * Statically reserved pools are always ready and this only reports so. The
 * user app slots past FMRB_USER_APP_STATIC_POOL_COUNT take their memory from
 * PSRAM here, on first use, and keep it. Returns false when PSRAM cannot spare
 * the pool, which is how a machine with less memory allows fewer concurrent
 * apps than there are slots. A paged pool takes its pages from the arena here
 * and gives them back in fmrb_mempool_release. Called under the app slot lock.
 *
 * The editor document and /tmp pools (POOL_ID_EDITOR_DOC, POOL_ID_TMPFS) take
 * their memory here too where FMRB_MEM_LAZY_DOC_TMPFS is set, on first use,
 * and keep it; their callers need no lock (fmrb_get_mempool_ptr is NULL for
 * them until then). Elsewhere they are static and always ready.
 */
bool fmrb_mempool_reserve(int32_t id);

/**
 * @brief Give a user app pool's memory back when its app slot is free again.
 *
 * Only the paged pools (FMRB_MEM_PAGED_APP_POOLS, doc/vm_mem_pages) have
 * anything to give back: their pages return to the arena. Elsewhere a pool
 * keeps its memory and this does nothing. The caller holds the app slot lock,
 * the same one fmrb_mempool_reserve is called under.
 */
void fmrb_mempool_release(int32_t id);

/**
 * @brief One more page for a running app's pool (doc/vm_mem_pages P2).
 *
 * For a paged user app pool that holds its pages: takes a free page (from the
 * arena while its free pages still hold every launch the free slots could
 * make, else one from PSRAM or the host's heap, kept), adds it to the pool's pages and returns
 * its address, with its size in *size. NULL when the pool is not paged, is at
 * its page limit (fmrb_mempool_set_page_limit, else FMRB_MEM_APP_MAX_PAGES), or
 * no page can be had. The page goes back with the
 * rest in fmrb_mempool_release. Called under the app slot lock.
 */
void *fmrb_mempool_grow(int32_t id, size_t *size);

/** @brief Pages a user app pool holds now (0 for a pool that is not paged). */
int fmrb_mempool_page_count(int32_t id);

/** No page limit (.app.toml unlimited_memory): the hosted builds only. */
#define FMRB_MEM_PAGES_UNLIMITED (-1)

/**
 * @brief Set how many pages a running app's paged pool may grow to (the
 *        app's .app.toml max_pages); 0 means FMRB_MEM_APP_MAX_PAGES.
 *
 * For a paged user app pool that holds its pages; capped at
 * FMRB_MEM_APP_PAGE_CAP. FMRB_MEM_PAGES_UNLIMITED lifts the limit on the
 * hosted builds (the page table and the host's reserve still stop the pool)
 * and means the default elsewhere. The limit is cleared by
 * fmrb_mempool_release. Does nothing for a pool that is not paged. Called
 * under the app slot lock.
 */
void fmrb_mempool_set_page_limit(int32_t id, int pages);

/** @brief The limit set with fmrb_mempool_set_page_limit (0: the default, or not paged;
 *         FMRB_MEM_PAGES_UNLIMITED: none). */
int fmrb_mempool_page_limit(int32_t id);

/** @brief Pages in use and pages in the table (0 and 0 when nothing is paged). */
void fmrb_mempool_page_usage(int *used, int *total);

/**
 * @brief Whether a pool id is one of this build's large user app pools
 *        (the ones an app with large_memory = 1 runs in).
 */
bool fmrb_mempool_is_user_large(int32_t id);

// Memory pool debugging functions
void fmrb_mempool_print_ranges(void);
void fmrb_mempool_check_pointer(const void* ptr);

// Pool management (thread-safe)
void fmrb_mem_init(void);
fmrb_mem_handle_t fmrb_mem_create_handle(void* pool, size_t size, enum FMRB_MEM_POOL_ID mem_pool_id);
/** Same, but without the create/destroy info logs. For throwaway
 *  per-request pools; long-lived pools should use the loud variant. */
fmrb_mem_handle_t fmrb_mem_create_handle_quiet(void* pool, size_t size, enum FMRB_MEM_POOL_ID mem_pool_id);
int fmrb_mem_destroy_handle(fmrb_mem_handle_t handle);

// Memory allocation functions. In a paged user app pool (doc/vm_mem_pages
// P3) malloc, calloc and realloc that fail add a page to the pool (the
// grow function below) and try once more.
void* fmrb_malloc(fmrb_mem_handle_t handle, size_t size);
void* fmrb_calloc(fmrb_mem_handle_t handle, size_t nmemb, size_t size);
void* fmrb_realloc(fmrb_mem_handle_t handle, void* ptr, size_t size);
void fmrb_free(fmrb_mem_handle_t handle, void* ptr);

/**
 * @brief fmrb_malloc that never adds a page, and does not log a failure.
 *
 * For a VM whose allocator answers a failure by collecting and asking again
 * (Lua): its first try leaves the room to the collector, and only the try
 * after the collection may add a page (fmrb_malloc).
 */
void* fmrb_malloc_no_grow(fmrb_mem_handle_t handle, size_t size);

/**
 * @brief Where a pool's next page comes from.
 *
 * Called by malloc, calloc and realloc of a user app pool (a pool id in the
 * user app ranges) that could not satisfy a request of need bytes, without
 * the pool's lock held. Returns a page and its size in *page_size, which the
 * handle then adds to its pool and keeps until it is destroyed (the page goes
 * back when the app's slot is free, fmrb_mempool_release); NULL when there is
 * no page for it. Set once at boot by the app framework; until then, and on
 * builds whose pools are not paged, pools do not grow.
 */
typedef void *(*fmrb_mem_grow_fn)(enum FMRB_MEM_POOL_ID id, size_t need, size_t *page_size);
void fmrb_mem_set_grow_fn(fmrb_mem_grow_fn fn);

/**
 * @brief The largest one request a page added to a pool can satisfy.
 *
 * 0 where pools do not grow. What a VM that adds its own heap areas
 * (MicroPython's split heap) may ask for at most in one piece.
 */
size_t fmrb_mem_grow_max(void);

// Pool operations
int fmrb_mem_handle_exist(enum FMRB_MEM_POOL_ID mem_pool_id);
int32_t fmrb_mem_check(fmrb_mem_handle_t handle);
int fmrb_mem_get_stats(fmrb_mem_handle_t handle, fmrb_pool_stats_t* stats);

// malloc for system functions
void* fmrb_sys_malloc(size_t size);
void* fmrb_sys_calloc(size_t nmemb, size_t size);
void* fmrb_sys_realloc(void* ptr, size_t size);
void fmrb_sys_free(void* ptr);
int fmrb_sys_mem_get_stats(fmrb_pool_stats_t* stats);

// Platform PSRAM information (ESP32 only)
void fmrb_mem_print_psram_info(void);

// One-line internal-RAM snapshot for the boot-time budget table
// (doc/reference/internal_ram_budget.md M-1). No-op on Linux.
void fmrb_mem_log_boot_snapshot(const char *label);

#ifdef __cplusplus
}
#endif
