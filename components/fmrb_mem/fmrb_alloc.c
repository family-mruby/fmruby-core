#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "fmrb_rtos.h"
#include "fmrb_log.h"
#include "fmrb_mem.h"
#include "fmrb_err.h"
#include "fmrb_attr.h"
#include "tlsf.h"

#ifndef CONFIG_IDF_TARGET_LINUX
#include "esp_heap_caps.h"
#endif

// Use fmrb_rtos abstraction for mutex
#define MUTEX_TYPE fmrb_semaphore_t
#define MUTEX_INIT(m) ((m) = fmrb_semaphore_create_mutex())
#define MUTEX_LOCK(m) fmrb_semaphore_take((m), FMRB_TICK_MAX)
#define MUTEX_UNLOCK(m) fmrb_semaphore_give((m))
#define MUTEX_DESTROY(m) fmrb_semaphore_delete((m))

static const char *TAG = "fmrb_alloc";

static fmrb_mem_handle_t system_handle = -1;

// Pool management structure
typedef struct fmrb_pool_node {
    fmrb_mem_handle_t handle;
    enum FMRB_MEM_POOL_ID mem_pool_id;
    tlsf_t tlsf;
    pool_t pool;
    MUTEX_TYPE mutex;
    struct fmrb_pool_node *next;
    // Lifecycle logs suppressed (throwaway per-request pools; see
    // fmrb_mem_create_handle_quiet).
    bool quiet;
#ifdef FMRB_MEM_PAGED_APP_POOLS
    // Pages added to the pool while its app runs, newest first (each one's
    // header heads the page; its TLSF pool follows the header).
    struct grown_page *grown;
#endif
} fmrb_pool_node_t;

#ifdef FMRB_MEM_PAGED_APP_POOLS
// The head of a page added to a pool: the list of the pool's added pages,
// walked for the statistics. Two words keep what follows aligned for TLSF.
typedef struct grown_page {
    struct grown_page *next;
    size_t bytes;
} grown_page_t;

// Set once at boot (fmrb_mem_set_grow_fn); in PSRAM, like the page table.
FMRB_EXT_RAM_BSS_ATTR static fmrb_mem_grow_fn g_grow_fn;
#endif

// Global pool list
static fmrb_pool_node_t *g_pool_list = NULL;
static MUTEX_TYPE g_list_mutex;
static bool g_list_mutex_initialized = false;
static fmrb_mem_handle_t g_next_handle = 1;

// Initialize global mutex
static void init_list_mutex(void) {
    if (!g_list_mutex_initialized) {
        MUTEX_INIT(g_list_mutex);
        g_list_mutex_initialized = true;
    }
}

// Find pool node by handle
static fmrb_pool_node_t* find_pool_node(fmrb_mem_handle_t handle) {
    fmrb_pool_node_t *node = g_pool_list;
    while (node != NULL) {
        if (node->handle == handle) {
            return node;
        }
        node = node->next;
    }
    return NULL;
}

// The next handle no live pool holds, in 1..FMRB_MEM_HANDLE_MAX. Handles are
// int8_t and some pools are made and destroyed per request (the editor's type
// inference makes one per completion/hover/signature/diagnose), so a plain
// counter runs past 127 within minutes of typing: it went negative, the caller
// took the pool for a failure and freed its memory while the node was still
// on the list, and the next allocation there overwrote the list. Handing out
// only handles that are free also keeps a wrapped counter from giving a new
// pool the handle of a live one. The counter rotates, so a handle just
// destroyed is not given again at once. Call with g_list_mutex held.
#define FMRB_MEM_HANDLE_MAX INT8_MAX
static fmrb_mem_handle_t take_free_handle(void) {
    for (int tries = 0; tries < FMRB_MEM_HANDLE_MAX; tries++) {
        fmrb_mem_handle_t h = g_next_handle;
        g_next_handle = (h >= FMRB_MEM_HANDLE_MAX) ? 1 : (fmrb_mem_handle_t)(h + 1);
        if (find_pool_node(h) == NULL) {
            return h;
        }
    }
    return -1;
}

// Create a new memory pool and return its handle
static fmrb_mem_handle_t create_handle_impl(void* pool, size_t size, enum FMRB_MEM_POOL_ID mem_pool_id, bool quiet) {
    if (pool == NULL || size == 0) {
        FMRB_LOGE(TAG, "Invalid parameters");
        return -1;
    }

    // Allocate pool node from the provided pool memory
    // Reserve space at the beginning of the pool for the node structure
    if (size < sizeof(fmrb_pool_node_t) + 1024) {
        FMRB_LOGE(TAG, "Pool too small");
        return -1;
    }

    fmrb_pool_node_t *node = (fmrb_pool_node_t*)pool;
    node->mem_pool_id = mem_pool_id;
    node->quiet = quiet;
#ifdef FMRB_MEM_PAGED_APP_POOLS
    node->grown = NULL;
#endif
    void *tlsf_pool_start = (void*)((char*)pool + sizeof(fmrb_pool_node_t));
    size_t tlsf_pool_size = size - sizeof(fmrb_pool_node_t);

    if (!quiet) {
        FMRB_LOGI(TAG, "create_handle: pool_id=%d, pool=%p, size=%zu, node_size=%zu, tlsf_start=%p, tlsf_size=%zu",
                  mem_pool_id, pool, size, sizeof(fmrb_pool_node_t), tlsf_pool_start, tlsf_pool_size);
    }

    // Create TLSF instance with the memory pool
    node->tlsf = tlsf_create_with_pool(tlsf_pool_start, tlsf_pool_size);
    if (node->tlsf == NULL) {
        FMRB_LOGE(TAG, "tlsf_create_with_pool FAILED: pool_id=%d, ptr=%p, size=%zu", mem_pool_id, tlsf_pool_start, tlsf_pool_size);
        return -1;
    }
    if (!quiet) {
        FMRB_LOGI(TAG, "create_handle: tlsf created OK, pool_id=%d", mem_pool_id);
    }

    node->pool = tlsf_get_pool(node->tlsf);

    // Initialize mutex for this pool
    MUTEX_INIT(node->mutex);

    // Assign handle and add to list
    MUTEX_LOCK(g_list_mutex);
    fmrb_mem_handle_t handle = take_free_handle();
    if (handle < 0) {
        MUTEX_UNLOCK(g_list_mutex);
        MUTEX_DESTROY(node->mutex);
        tlsf_destroy(node->tlsf);
        FMRB_LOGE(TAG, "No free pool handle: pool_id=%d", mem_pool_id);
        return -1;
    }
    node->handle = handle;
    node->next = g_pool_list;
    g_pool_list = node;
    MUTEX_UNLOCK(g_list_mutex);

    if (!quiet) {
        FMRB_LOGI(TAG, "Created pool handle=%d, size=%zu", node->handle, tlsf_pool_size);
    }
    return node->handle;
}

fmrb_mem_handle_t fmrb_mem_create_handle(void* pool, size_t size, enum FMRB_MEM_POOL_ID mem_pool_id) {
    return create_handle_impl(pool, size, mem_pool_id, false);
}

// Same as fmrb_mem_create_handle but without the lifecycle logs. For
// throwaway per-request pools (the editor's type inference makes one per
// completion/hover/diagnose); long-lived pools should stay on the loud
// variant, their logs are what ties handles to apps in the boot log.
fmrb_mem_handle_t fmrb_mem_create_handle_quiet(void* pool, size_t size, enum FMRB_MEM_POOL_ID mem_pool_id) {
    return create_handle_impl(pool, size, mem_pool_id, true);
}

// Destroy a memory pool
int fmrb_mem_destroy_handle(fmrb_mem_handle_t handle) {
    MUTEX_LOCK(g_list_mutex);

    fmrb_pool_node_t *prev = NULL;
    fmrb_pool_node_t *node = g_pool_list;

    while (node != NULL) {
        if (node->handle == handle) {
            // Remove from list
            if (prev == NULL) {
                g_pool_list = node->next;
            } else {
                prev->next = node->next;
            }

            MUTEX_UNLOCK(g_list_mutex);

            // Destroy TLSF and mutex
            tlsf_destroy(node->tlsf);
            MUTEX_DESTROY(node->mutex);

            // Note: We don't free the node itself as it's part of the original pool memory
            if (!node->quiet) {
                FMRB_LOGI(TAG, "Destroyed pool handle=%d", handle);
            }
            return 0;
        }
        prev = node;
        node = node->next;
    }

    MUTEX_UNLOCK(g_list_mutex);
    FMRB_LOGE(TAG, "Pool handle not found: %d", handle);
    return -1;
}

static fmrb_pool_node_t *lookup_node(fmrb_mem_handle_t handle) {
    MUTEX_LOCK(g_list_mutex);
    fmrb_pool_node_t *node = find_pool_node(handle);
    MUTEX_UNLOCK(g_list_mutex);
    if (node == NULL) {
        FMRB_LOGE(TAG, "Pool handle not found: %d", handle);
    }
    return node;
}

void fmrb_mem_set_grow_fn(fmrb_mem_grow_fn fn) {
#ifdef FMRB_MEM_PAGED_APP_POOLS
    g_grow_fn = fn;
#else
    (void)fn;
#endif
}

#ifdef FMRB_MEM_PAGED_APP_POOLS
// The largest request a fresh page satisfies. TLSF's good-fit search rounds a
// large request up to the next of its 32 sub-lists (up to 1/32 of the size,
// more than 1/17 never), so a request near the page's size fails on an empty
// page. A 16th of the page and 1 KB (the page's header, TLSF's pool overhead
// and a block header) cover the rounding.
#define GROW_MAX_REQUEST (FMRB_MEM_PAGE_SIZE - FMRB_MEM_PAGE_SIZE / 16 - 1024)
#endif

size_t fmrb_mem_grow_max(void) {
#ifdef FMRB_MEM_PAGED_APP_POOLS
    return g_grow_fn ? GROW_MAX_REQUEST : 0;
#else
    return 0;
#endif
}

// Add a page to a user app pool that could not satisfy a request of need
// bytes (doc/vm_mem_pages P3). Called without the node's lock: the grow
// function takes the app slot lock, which is never taken inside a pool lock.
static bool grow_pool(fmrb_pool_node_t *node, size_t need) {
#ifdef FMRB_MEM_PAGED_APP_POOLS
    // Only the user app pools: a failure in a system pool must not reach for
    // the slot lock (its caller may hold it already).
    if (!g_grow_fn || node->mem_pool_id < POOL_ID_USER_APP0 ||
        node->mem_pool_id >= POOL_ID_USER_APP_LARGE_END) {
        return false;
    }
    // A request no page holds is not helped by one (the page would only sit
    // in the pool until the app ends).
    if (need > GROW_MAX_REQUEST) {
        return false;
    }
    size_t page_size = 0;
    void *page = g_grow_fn(node->mem_pool_id, need + sizeof(grown_page_t) + tlsf_pool_overhead() +
                           tlsf_alloc_overhead(), &page_size);
    if (page == NULL) {
        return false;
    }
    grown_page_t *head = (grown_page_t *)page;
    head->bytes = page_size - sizeof(grown_page_t);
    MUTEX_LOCK(node->mutex);
    pool_t pool = tlsf_add_pool(node->tlsf, head + 1, head->bytes);
    if (pool != NULL) {
        head->next = node->grown;
        node->grown = head;
    }
    MUTEX_UNLOCK(node->mutex);
    if (pool == NULL) {
        // Not expected (pages are aligned and well within TLSF's sizes); the
        // page stays with the app's pool until it is given back.
        FMRB_LOGE(TAG, "Pool %d: page %p was not added", node->mem_pool_id, page);
        return false;
    }
    return true;
#else
    (void)node;
    (void)need;
    return false;
#endif
}

static void *pool_malloc(fmrb_pool_node_t *node, size_t size, bool may_grow) {
    MUTEX_LOCK(node->mutex);
    void *ptr = tlsf_malloc(node->tlsf, size);
    MUTEX_UNLOCK(node->mutex);
    if (ptr == NULL && size > 0 && may_grow && grow_pool(node, size)) {
        MUTEX_LOCK(node->mutex);
        ptr = tlsf_malloc(node->tlsf, size);
        MUTEX_UNLOCK(node->mutex);
    }
    return ptr;
}

// Allocate memory from a pool
void* fmrb_malloc(fmrb_mem_handle_t handle, size_t size) {
    fmrb_pool_node_t *node = lookup_node(handle);
    if (node == NULL) {
        return NULL;
    }
    void *ptr = pool_malloc(node, size, true);
    if (ptr == NULL && size > 0) {
        FMRB_LOGE(TAG, "fmrb_malloc FAILED: handle=%d, pool_id=%d, size=%zu",
                  handle, node->mem_pool_id, size);
    }
    return ptr;
}

void* fmrb_malloc_no_grow(fmrb_mem_handle_t handle, size_t size) {
    fmrb_pool_node_t *node = lookup_node(handle);
    if (node == NULL) {
        return NULL;
    }
    return pool_malloc(node, size, false);
}

// Calloc from a pool
void* fmrb_calloc(fmrb_mem_handle_t handle, size_t nmemb, size_t size) {
    fmrb_pool_node_t *node = lookup_node(handle);
    if (node == NULL) {
        return NULL;
    }
    size_t total_size = nmemb * size;
    void *ptr = pool_malloc(node, total_size, true);
    if (ptr != NULL) {
        memset(ptr, 0, total_size);
    }
    return ptr;
}

// Realloc from a pool. A failed realloc leaves the block as it was, so after
// a page is added it is simply asked again (TLSF moves the block there).
void* fmrb_realloc(fmrb_mem_handle_t handle, void* ptr, size_t size) {
    fmrb_pool_node_t *node = lookup_node(handle);
    if (node == NULL) {
        return NULL;
    }
    MUTEX_LOCK(node->mutex);
    void *new_ptr = tlsf_realloc(node->tlsf, ptr, size);
    MUTEX_UNLOCK(node->mutex);
    if (new_ptr == NULL && size > 0 && grow_pool(node, size)) {
        MUTEX_LOCK(node->mutex);
        new_ptr = tlsf_realloc(node->tlsf, ptr, size);
        MUTEX_UNLOCK(node->mutex);
    }
    return new_ptr;
}

// Free memory from a pool
void fmrb_free(fmrb_mem_handle_t handle, void* ptr) {
    if (ptr == NULL) {
        return;
    }

    MUTEX_LOCK(g_list_mutex);
    fmrb_pool_node_t *node = find_pool_node(handle);
    MUTEX_UNLOCK(g_list_mutex);

    if (node == NULL) {
        FMRB_LOGE(TAG, "Pool handle not found: %d", handle);
        return;
    }

    MUTEX_LOCK(node->mutex);
    tlsf_free(node->tlsf, ptr);
    MUTEX_UNLOCK(node->mutex);
}

// Check integrity of a pool
int32_t fmrb_mem_check(fmrb_mem_handle_t handle) {
    MUTEX_LOCK(g_list_mutex);
    fmrb_pool_node_t *node = find_pool_node(handle);
    MUTEX_UNLOCK(g_list_mutex);

    if (node == NULL) {
        FMRB_LOGE(TAG, "Pool handle not found: %d", handle);
        return -1;
    }

    MUTEX_LOCK(node->mutex);
    int32_t result = tlsf_check(node->tlsf);
    MUTEX_UNLOCK(node->mutex);

    return result;
}

// Block counting callback
static void fmrb_count_blocks(void* ptr, size_t size, int used, void* user) {
    fmrb_pool_stats_t* stats = (fmrb_pool_stats_t*)user;
    int32_t used_i32 = (int32_t)used;
    if (used_i32) {
        stats->used_size += size;
        stats->used_blocks++;
    } else {
        stats->free_size += size;
        stats->free_blocks++;
        if (size > stats->largest_free) stats->largest_free = size;
    }
    stats->total_size += size;
}

int fmrb_mem_handle_exist(enum FMRB_MEM_POOL_ID id){
    MUTEX_LOCK(g_list_mutex);
    fmrb_pool_node_t *node = g_pool_list;
    while (node != NULL) {
        if (node->mem_pool_id == id) {
            MUTEX_UNLOCK(g_list_mutex);
            return 1;  // Found
        }
        node = node->next;
    }
    MUTEX_UNLOCK(g_list_mutex);
    return 0;  // Not found
}

// Get statistics for a pool
int fmrb_mem_get_stats(fmrb_mem_handle_t handle, fmrb_pool_stats_t* stats) {
    if (stats == NULL) {
        return -1;
    }
    MUTEX_LOCK(g_list_mutex);
    fmrb_pool_node_t *node = find_pool_node(handle);
    MUTEX_UNLOCK(g_list_mutex);

    if (node == NULL || node->pool == NULL) {
        FMRB_LOGE(TAG, "Pool handle not found: %d", handle);
        return -1;
    }

    MUTEX_LOCK(node->mutex);
    memset(stats, 0, sizeof(fmrb_pool_stats_t));
    tlsf_walk_pool(node->pool, fmrb_count_blocks, stats);
#ifdef FMRB_MEM_PAGED_APP_POOLS
    for (grown_page_t *g = node->grown; g != NULL; g = g->next) {
        tlsf_walk_pool(g + 1, fmrb_count_blocks, stats);
    }
#endif
    MUTEX_UNLOCK(node->mutex);

    return 0;
}

static void fmrb_sys_mem_init(void){
    void* sys_pool = fmrb_get_mempool_ptr(POOL_ID_SYSTEM);
    FMRB_LOGI(TAG, "sys_mem_init: pool_ptr=%p, pool_size=%d", sys_pool, FMRB_MEM_POOL_SIZE_SYSTEM);
    system_handle = fmrb_mem_create_handle(sys_pool, FMRB_MEM_POOL_SIZE_SYSTEM, POOL_ID_SYSTEM);
    FMRB_LOGI(TAG, "System mem allocator initialized. Handle = %d", system_handle);

    // Verify: try a small allocation
    void* test = fmrb_sys_malloc(64);
    if (test) {
        FMRB_LOGI(TAG, "sys_mem verify: 64 byte alloc OK at %p", test);
        fmrb_sys_free(test);
    } else {
        FMRB_LOGE(TAG, "sys_mem verify: 64 byte alloc FAILED!");
    }
}

void* fmrb_sys_malloc(size_t size)
{
    void* ptr = fmrb_malloc(system_handle, size);
    if (ptr == NULL) {
        FMRB_LOGE(TAG, "fmrb_sys_malloc FAILED: size=%zu, handle=%d", size, system_handle);
    }
    return ptr;
}

void* fmrb_sys_calloc(size_t nmemb, size_t size)
{
    void* ptr = fmrb_calloc(system_handle, nmemb, size);
    if (ptr == NULL) {
        FMRB_LOGE(TAG, "fmrb_sys_calloc FAILED: nmemb=%zu, size=%zu, handle=%d",
                  nmemb, size, system_handle);
    }
    return ptr;
}

void* fmrb_sys_realloc(void* ptr, size_t size)
{
    void* new_ptr = fmrb_realloc(system_handle, ptr, size);
    if (new_ptr == NULL && size > 0) {
        FMRB_LOGE(TAG, "fmrb_sys_realloc FAILED: size=%zu, handle=%d", size, system_handle);
    }
    return new_ptr;
}

void fmrb_sys_free(void* ptr)
{
    fmrb_free(system_handle, ptr);
}

void fmrb_mem_init(void){
    static bool initialized = false;
    if(initialized == true)
    {
        return;
    }
    initialized = true;

    init_list_mutex();
    fmrb_sys_mem_init();
}

// Get statistics for system pool
int fmrb_sys_mem_get_stats(fmrb_pool_stats_t* stats)
{
    if (system_handle < 0) {
        FMRB_LOGE(TAG, "System pool not initialized");
        return -1;
    }
    return fmrb_mem_get_stats(system_handle, stats);
}

// One-line internal-RAM snapshot for the boot-time budget table
// (doc/reference/internal_ram_budget.md M-1). Grep the boot log for "M1|" and diff
// consecutive lines to see what each init step costs.
void fmrb_mem_log_boot_snapshot(const char *label)
{
#ifndef CONFIG_IDF_TARGET_LINUX
    FMRB_LOGI(TAG, "M1|%s|internal=%u|largest=%u|psram=%u",
              label,
              (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
              (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
              (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
#else
    (void)label;
#endif
}

// Print PSRAM information (ESP32 only)
void fmrb_mem_print_psram_info(void)
{
#ifndef CONFIG_IDF_TARGET_LINUX
    size_t free_psram = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    size_t total_psram = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);

    if (total_psram > 0) {
        size_t used_psram = total_psram - free_psram;
        FMRB_LOGI(TAG, "PSRAM Total: %zu KB", total_psram / 1024);
        FMRB_LOGI(TAG, "PSRAM Used:  %zu KB (%zu%%)",
                  used_psram / 1024,
                  (used_psram * 100) / total_psram);
        FMRB_LOGI(TAG, "PSRAM Free:  %zu KB (%zu%%)",
                  free_psram / 1024,
                  (free_psram * 100) / total_psram);
    } else {
        FMRB_LOGI(TAG, "PSRAM: Not available");
    }
#endif
}
