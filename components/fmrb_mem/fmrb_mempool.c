#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#ifndef CONFIG_IDF_TARGET_LINUX
#include "esp_heap_caps.h"
#endif
#include "fmrb_hal.h"
#include "fmrb_mem.h"
#include "fmrb_log.h"
#include "fmrb_attr.h"
#ifdef FMRB_MEM_PAGED_APP_POOLS
#include "fmrb_mempage.h"
#endif

#define TAG "MEMPOOL"

FMRB_EXT_RAM_BSS_ATTR static unsigned char __attribute__((aligned(8))) g_mempool_system[FMRB_MEM_POOL_SIZE_SYSTEM];
FMRB_EXT_RAM_BSS_ATTR static unsigned char __attribute__((aligned(8))) g_mempool_kernel[FMRB_MEM_POOL_SIZE_KERNEL];
FMRB_EXT_RAM_BSS_ATTR static unsigned char __attribute__((aligned(8))) g_mempool_system_app[FMRB_MEM_POOL_SIZE_SYSTEM_APP];
FMRB_EXT_RAM_BSS_ATTR static unsigned char __attribute__((aligned(8))) g_mempool_system_overlay[FMRB_MEM_POOL_SIZE_SYSTEM_OVERLAY];
#ifdef FMRB_MEM_PAGED_APP_POOLS
// The user app pools are runs of pages of this arena (fmrb_mem_config.h).
// Pages are multiples of 8, so every page keeps the alignment of the first.
FMRB_EXT_RAM_BSS_ATTR static unsigned char __attribute__((aligned(8))) g_mempage_arena_mem[FMRB_MEM_ARENA_PAGES][FMRB_MEM_PAGE_SIZE];
#else
// Each row of these is one pool; the sizes are multiples of 8, so every row
// keeps the alignment of the first.
FMRB_EXT_RAM_BSS_ATTR static unsigned char __attribute__((aligned(8))) g_mempool_user_app[FMRB_USER_APP_STATIC_POOL_COUNT][FMRB_MEM_POOL_SIZE_USER_APP];
FMRB_EXT_RAM_BSS_ATTR static unsigned char __attribute__((aligned(8))) g_mempool_user_app_large[FMRB_USER_APP_LARGE_STATIC_POOL_COUNT][FMRB_MEM_POOL_SIZE_USER_APP_LARGE];
#endif
#ifdef FMRB_MEM_LAZY_DOC_TMPFS
// Taken from PSRAM (the host's heap) by fmrb_mempool_reserve the first time
// the editor or /tmp needs them, then kept (fmrb_mem_config.h).
static unsigned char *g_mempool_editor_doc;
static unsigned char *g_mempool_tmpfs;
#else
FMRB_EXT_RAM_BSS_ATTR static unsigned char __attribute__((aligned(8))) g_mempool_editor_doc[FMRB_MEM_POOL_SIZE_EDITOR_DOC];
FMRB_EXT_RAM_BSS_ATTR static unsigned char __attribute__((aligned(8))) g_mempool_tmpfs[FMRB_MEM_POOL_SIZE_TMPFS];
#endif
FMRB_EXT_RAM_BSS_ATTR static unsigned char __attribute__((aligned(8))) g_mempool_log_buffer[FMRB_MEM_POOL_SIZE_LOG_BUFFER];

// The ids past FMRB_USER_APP_POOL_COUNT and past the large pool count are not
// this build's pools at all: their size is 0 and they have no memory, so
// fmrb_mempool_reserve refuses them.
_Static_assert(FMRB_USER_APP_POOL_COUNT >= FMRB_USER_APP_STATIC_POOL_COUNT,
               "there must be at least as many app pools as statically reserved ones");
_Static_assert(FMRB_USER_APP_POOL_COUNT <= FMRB_USER_APP_COUNT,
               "the ordinary pools must fit in their id run");
_Static_assert(FMRB_USER_APP_LARGE_STATIC_POOL_COUNT >= 1 &&
               FMRB_USER_APP_LARGE_POOL_COUNT >= FMRB_USER_APP_LARGE_STATIC_POOL_COUNT,
               "there must be a static large pool, and no more of them than large pools");
_Static_assert(
               POOL_ID_USER_APP_LARGE + FMRB_USER_APP_LARGE_POOL_COUNT <= POOL_ID_USER_APP_LARGE_END,
               "the large pools must fit in their id run");
_Static_assert(POOL_ID_USER_APP4 < POOL_ID_USER_APP_LARGE,
               "the named user app pools must fit inside the user app run");

#ifdef FMRB_MEM_PAGED_APP_POOLS
_Static_assert(FMRB_MEM_POOL_SIZE_USER_APP == FMRB_USER_APP_PAGES * FMRB_MEM_PAGE_SIZE &&
               FMRB_MEM_POOL_SIZE_USER_APP_LARGE == FMRB_USER_APP_LARGE_PAGES * FMRB_MEM_PAGE_SIZE,
               "the app pool sizes must be whole pages");
_Static_assert(FMRB_MEM_ARENA_PAGES <= FMRB_MEMPAGE_MAX_PAGES, "too many pages for the arena");

#define PAGED_ROWS (FMRB_USER_APP_POOL_COUNT + FMRB_USER_APP_LARGE_POOL_COUNT)
_Static_assert(FMRB_MEM_MAX_PAGES <= FMRB_MEMPAGE_MAX_PAGES && FMRB_MEM_MAX_PAGES >= FMRB_MEM_ARENA_PAGES,
               "the page limit must fit the in-use word and hold the arena");

// The page table, in PSRAM with the arena (a few hundred bytes that internal
// RAM does not have to carry). Written only under the app slot lock
// (fmrb_mempool_reserve, fmrb_mempool_grow, fmrb_mempool_release).
typedef struct {
    fmrb_mempage_arena_t arena;
    // Pages taken from PSRAM (the host's heap) after boot, kept for good.
    void *added[FMRB_MEMPAGE_MAX_PAGES];
    // The pages each user app pool holds, one bit per page. Ordinary pools
    // first, then the large ones.
    uint32_t pages[PAGED_ROWS];
    // The first page of the run the pool started with, plus one (0: the pool
    // holds no pages). Its VM's allocator lives at the front of that page.
    uint8_t first[PAGED_ROWS];
    // The most pages the pool may grow to, from the app's .app.toml
    // max_pages (0: FMRB_MEM_APP_MAX_PAGES). Cleared when the pages go back.
    uint8_t limit[PAGED_ROWS];
} paged_table_t;
FMRB_EXT_RAM_BSS_ATTR static paged_table_t g_paged;

// The row of the table for a user app pool id, or -1.
static int paged_pool_row(int32_t id)
{
    if (id >= POOL_ID_USER_APP0 && id < POOL_ID_USER_APP0 + FMRB_USER_APP_POOL_COUNT) {
        return (int)(id - POOL_ID_USER_APP0);
    }
    if (id >= POOL_ID_USER_APP_LARGE && id < POOL_ID_USER_APP_LARGE + FMRB_USER_APP_LARGE_POOL_COUNT) {
        return FMRB_USER_APP_POOL_COUNT + (int)(id - POOL_ID_USER_APP_LARGE);
    }
    return -1;
}

static void* paged_pool_ptr(int row)
{
    if (!g_paged.first[row]) {
        return NULL;
    }
    return fmrb_mempage_addr(&g_paged.arena, g_paged.first[row] - 1);
}
#else
// The ordinary pools past FMRB_USER_APP_STATIC_POOL_COUNT: empty until
// fmrb_mempool_reserve fills them in, the first time an app is given one. The
// static pools are not in a table: fmrb_get_mempool_ptr names them in code, so
// a table of addresses (one word per pool id, in internal RAM) does not have to
// grow with the pool ids. The S3 has no on-demand pools and no table at all.
#define DYN_POOL_COUNT (FMRB_USER_APP_POOL_COUNT - FMRB_USER_APP_STATIC_POOL_COUNT)
#if DYN_POOL_COUNT > 0
static unsigned char* g_mempool_dyn[DYN_POOL_COUNT];
#endif
// The large pools past FMRB_USER_APP_LARGE_STATIC_POOL_COUNT, taken the same
// way.
#define DYN_LARGE_POOL_COUNT (FMRB_USER_APP_LARGE_POOL_COUNT - FMRB_USER_APP_LARGE_STATIC_POOL_COUNT)
#if DYN_LARGE_POOL_COUNT > 0
static unsigned char* g_mempool_large_dyn[DYN_LARGE_POOL_COUNT];
#endif

#endif

void* fmrb_get_mempool_ptr(int32_t id){
#ifdef FMRB_MEM_PAGED_APP_POOLS
    const int row = paged_pool_row(id);
    if (row >= 0) {
        return paged_pool_ptr(row);
    }
#else
    if (id >= POOL_ID_USER_APP0 && id < POOL_ID_USER_APP0 + FMRB_USER_APP_POOL_COUNT) {
        const int32_t n = id - POOL_ID_USER_APP0;
        if (n < FMRB_USER_APP_STATIC_POOL_COUNT) {
            return g_mempool_user_app[n];
        }
#if DYN_POOL_COUNT > 0
        return g_mempool_dyn[n - FMRB_USER_APP_STATIC_POOL_COUNT];
#else
        return NULL;
#endif
    }
    if (id >= POOL_ID_USER_APP_LARGE && id < POOL_ID_USER_APP_LARGE + FMRB_USER_APP_LARGE_POOL_COUNT) {
        const int32_t n = id - POOL_ID_USER_APP_LARGE;
        if (n < FMRB_USER_APP_LARGE_STATIC_POOL_COUNT) {
            return g_mempool_user_app_large[n];
        }
#if DYN_LARGE_POOL_COUNT > 0
        return g_mempool_large_dyn[n - FMRB_USER_APP_LARGE_STATIC_POOL_COUNT];
#else
        return NULL;
#endif
    }
#endif
    switch (id) {
        case POOL_ID_SYSTEM:         return g_mempool_system;
        case POOL_ID_KERNEL:         return g_mempool_kernel;
        case POOL_ID_SYSTEM_APP:     return g_mempool_system_app;
        case POOL_ID_SYSTEM_OVERLAY: return g_mempool_system_overlay;
        case POOL_ID_EDITOR_DOC:     return g_mempool_editor_doc;
        case POOL_ID_TMPFS:          return g_mempool_tmpfs;
        case POOL_ID_LOG_BUFFER:     return g_mempool_log_buffer;
        default:                     return NULL;
    }
}

#ifdef FMRB_MEM_LAZY_DOC_TMPFS
// The editor document and /tmp pools: the first caller takes the block, and
// it is kept from then on (giving megabytes back to the PSRAM heap only to ask
// for them again is how that heap gets fragmented). Their callers are not
// under one lock -- the editor's task and the /tmp VFS -- so the block is
// published with a compare-and-swap, and a caller that lost the race frees
// its own. Returns -1 for any other pool, else whether the pool has memory.
static int lazy_pool_reserve(int32_t id)
{
    unsigned char **slot;
    if (id == POOL_ID_EDITOR_DOC) {
        slot = &g_mempool_editor_doc;
    } else if (id == POOL_ID_TMPFS) {
        slot = &g_mempool_tmpfs;
    } else {
        return -1;
    }
    if (__atomic_load_n(slot, __ATOMIC_ACQUIRE)) {
        return 1;
    }
    const size_t size = fmrb_get_mempool_size(id);
#ifdef CONFIG_IDF_TARGET_LINUX
    unsigned char *p = (unsigned char *)malloc(size);
#else
    unsigned char *p = (unsigned char *)heap_caps_aligned_alloc(8, size, MALLOC_CAP_SPIRAM);
#endif
    if (!p) {
        FMRB_LOGE(TAG, "Pool %d (%s): no PSRAM for %zu KB", (int)id,
                  id == POOL_ID_TMPFS ? "TMPFS" : "EDITOR_DOC", size / 1024);
        return 0;
    }
    unsigned char *expected = NULL;
    if (!__atomic_compare_exchange_n(slot, &expected, p, false,
                                     __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
#ifdef CONFIG_IDF_TARGET_LINUX
        free(p);
#else
        heap_caps_free(p);
#endif
        return 1;
    }
    FMRB_LOGI(TAG, "Pool %d (%s) taken from PSRAM: %zu KB at %p", (int)id,
              id == POOL_ID_TMPFS ? "TMPFS" : "EDITOR_DOC", size / 1024, p);
    return 1;
}
#else
static int lazy_pool_reserve(int32_t id)
{
    (void)id;
    return -1;
}
#endif

#ifdef FMRB_MEM_PAGED_APP_POOLS
// Paged: the pool takes its run of pages from the arena, and gives them back
// in fmrb_mempool_release. An ordinary pool's single page comes from the back
// of the arena and a large pool's run from the front, which keeps the runs
// from being cut up by single pages: with the arena as large as every pool
// at once, any mix of apps the pool ids allow finds its pages
// (test/fmrb_mem/page_test.c checks it).
static bool paged_arena_ready(void)
{
    if (g_paged.arena.base) {
        return true;
    }
    return fmrb_mempage_init(&g_paged.arena, g_mempage_arena_mem, FMRB_MEM_PAGE_SIZE,
                             FMRB_MEM_ARENA_PAGES);
}

static int popcount32(uint32_t v)
{
    return __builtin_popcount(v);
}

// "8,7,10": the pages of a mask, for the log.
static void pages_text(uint32_t mask, char *out, size_t cap)
{
    size_t n = 0;
    for (int i = 0; i < FMRB_MEMPAGE_MAX_PAGES && n + 4 < cap; i++) {
        if (mask & (1u << i)) {
            if (n) out[n++] = ',';
            if (i >= 10) out[n++] = (char)('0' + i / 10);
            out[n++] = (char)('0' + i % 10);
        }
    }
    out[n] = '\0';
}

// Take n pages in one block from PSRAM (the host's heap) and add them to the
// table, free. They are kept for good, like the on-demand pools before them:
// handing megabytes back to the PSRAM heap only to ask for them again is how
// that heap gets fragmented. Refused past FMRB_MEM_MAX_PAGES, and when PSRAM
// would keep less than FMRB_MEM_PSRAM_KEEP for the rest of the machine.
static bool paged_add_from_heap(int n)
{
    const size_t bytes = (size_t)n * FMRB_MEM_PAGE_SIZE;
    if (g_paged.arena.page_count + n > FMRB_MEM_MAX_PAGES) {
        FMRB_LOGW(TAG, "Pages: %d more would pass the limit of %d", n, FMRB_MEM_MAX_PAGES);
        return false;
    }
#ifdef CONFIG_IDF_TARGET_LINUX
    unsigned char *p = (unsigned char *)malloc(bytes);
#else
    const size_t psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    if (psram_free < bytes + FMRB_MEM_PSRAM_KEEP) {
        FMRB_LOGW(TAG, "Pages: PSRAM has %zu KB free, %d more pages would leave less than %d KB",
                  psram_free / 1024, n, FMRB_MEM_PSRAM_KEEP / 1024);
        return false;
    }
    unsigned char *p = (unsigned char *)heap_caps_aligned_alloc(8, bytes, MALLOC_CAP_SPIRAM);
#endif
    if (!p) {
        FMRB_LOGW(TAG, "Pages: no block of %zu KB for %d more pages", bytes / 1024, n);
        return false;
    }
    const int first = fmrb_mempage_add(&g_paged.arena, g_paged.added, p, n);
    if (first < 0) {
#ifdef CONFIG_IDF_TARGET_LINUX
        free(p);
#else
        heap_caps_free(p);
#endif
        return false;
    }
    FMRB_LOGI(TAG, "Pages: took %d-%d from %s (%zu KB at %p); the table has %d pages",
              first, first + n - 1,
#ifdef CONFIG_IDF_TARGET_LINUX
              "the heap",
#else
              "PSRAM",
#endif
              bytes / 1024, p, g_paged.arena.page_count);
    return true;
}

bool fmrb_mempool_reserve(int32_t id)
{
    const int lazy = lazy_pool_reserve(id);
    if (lazy >= 0) {
        return lazy == 1;
    }
    const int row = paged_pool_row(id);
    if (row < 0) {
        // Every other pool with a size is static.
        return fmrb_get_mempool_ptr(id) != NULL;
    }
    if (g_paged.first[row]) {
        return true;
    }
    if (!paged_arena_ready()) {
        return false;
    }
    const int n = fmrb_mempool_is_user_large(id) ? FMRB_USER_APP_LARGE_PAGES : FMRB_USER_APP_PAGES;
    int first = fmrb_mempage_alloc(&g_paged.arena, n, n == 1);
    if (first < 0) {
        // Pages that other apps grew into can leave the arena without a run
        // for this one: add the run from PSRAM, as the on-demand pools did.
        if (paged_add_from_heap(n)) {
            first = fmrb_mempage_alloc(&g_paged.arena, n, n == 1);
        }
    }
    if (first < 0) {
        FMRB_LOGE(TAG, "Pool %d: no run of %d free pages (%d of %d in use)", (int)id, n,
                  fmrb_mempage_used_count(&g_paged.arena), g_paged.arena.page_count);
        return false;
    }
    g_paged.first[row] = (uint8_t)(first + 1);
    g_paged.pages[row] = (n >= 32 ? 0xFFFFFFFFu : ((1u << n) - 1u)) << first;
    FMRB_LOGI(TAG, "Pool %d took pages %d-%d (%zu KB); %d of %d pages in use", (int)id,
              first, first + n - 1, (size_t)n * FMRB_MEM_PAGE_SIZE / 1024,
              fmrb_mempage_used_count(&g_paged.arena), g_paged.arena.page_count);
    return true;
}

// Pages the free app slots could still ask for at their launches: two for
// each large pool nobody holds (an ordinary app takes a large pool when the
// ordinary ones are busy, so this is the most they can need), one for each
// slot past those. free_slots counts the pools nobody holds, capped at the
// slots that are not running a pool-holding app.
static int paged_launch_reserve(void)
{
    int held = 0, large_free = 0;
    for (int row = 0; row < PAGED_ROWS; row++) {
        if (g_paged.pages[row]) {
            held++;
        } else if (row >= FMRB_USER_APP_POOL_COUNT) {
            large_free++;
        }
    }
    int free_slots = FMRB_USER_APP_COUNT - held;
    if (free_slots < 0) free_slots = 0;
    const int large = large_free < free_slots ? large_free : free_slots;
    return large * FMRB_USER_APP_LARGE_PAGES + (free_slots - large) * FMRB_USER_APP_PAGES;
}

void *fmrb_mempool_grow(int32_t id, size_t *size)
{
    if (size) *size = 0;
    const int row = paged_pool_row(id);
    if (row < 0 || !g_paged.first[row]) {
        return NULL;
    }
    const int held = popcount32(g_paged.pages[row]);
    const int limit = g_paged.limit[row] ? g_paged.limit[row] : FMRB_MEM_APP_MAX_PAGES;
    if (held >= limit) {
        FMRB_LOGW(TAG, "Pool %d: at its limit of %d pages", (int)id, limit);
        return NULL;
    }
    // A page of the arena only while the free ones still hold every launch
    // the free slots could make; otherwise one from PSRAM.
    if (fmrb_mempage_free_count(&g_paged.arena) - 1 < paged_launch_reserve()) {
        if (!paged_add_from_heap(1)) {
            return NULL;
        }
    }
    const int page = fmrb_mempage_alloc(&g_paged.arena, 1, true);
    if (page < 0) {
        return NULL;
    }
    g_paged.pages[row] |= 1u << page;
    char list[64];
    pages_text(g_paged.pages[row], list, sizeof(list));
    FMRB_LOGI(TAG, "Pool %d grew by page %d (holds %s, %d KB); %d of %d pages in use", (int)id, page,
              list, (held + 1) * (FMRB_MEM_PAGE_SIZE / 1024),
              fmrb_mempage_used_count(&g_paged.arena), g_paged.arena.page_count);
    if (size) *size = FMRB_MEM_PAGE_SIZE;
    return fmrb_mempage_addr(&g_paged.arena, page);
}

int fmrb_mempool_page_count(int32_t id)
{
    const int row = paged_pool_row(id);
    return row < 0 ? 0 : popcount32(g_paged.pages[row]);
}

void fmrb_mempool_set_page_limit(int32_t id, int pages)
{
    const int row = paged_pool_row(id);
    if (row < 0 || !g_paged.first[row]) {
        return;
    }
    if (pages < 0) pages = 0;
    if (pages > FMRB_MEM_MAX_PAGES) pages = FMRB_MEM_MAX_PAGES;
    g_paged.limit[row] = (uint8_t)pages;
}

int fmrb_mempool_page_limit(int32_t id)
{
    const int row = paged_pool_row(id);
    return row < 0 ? 0 : g_paged.limit[row];
}

void fmrb_mempool_page_usage(int *used, int *total)
{
    if (used) *used = fmrb_mempage_used_count(&g_paged.arena);
    if (total) *total = g_paged.arena.page_count;
}

void fmrb_mempool_release(int32_t id)
{
    const int row = paged_pool_row(id);
    if (row < 0 || !g_paged.first[row]) {
        return;
    }
    const uint32_t mask = g_paged.pages[row];
    g_paged.first[row] = 0;
    g_paged.pages[row] = 0;
    g_paged.limit[row] = 0;
    for (int i = 0; i < FMRB_MEMPAGE_MAX_PAGES; i++) {
        if ((mask & (1u << i)) && !fmrb_mempage_free(&g_paged.arena, i, 1)) {
            FMRB_LOGE(TAG, "Pool %d: page %d was not in use", (int)id, i);
        }
    }
    char list[64];
    pages_text(mask, list, sizeof(list));
    FMRB_LOGI(TAG, "Pool %d gave back pages %s; %d of %d pages in use", (int)id,
              list, fmrb_mempage_used_count(&g_paged.arena), g_paged.arena.page_count);
}
#else
// Make sure a pool has memory behind it, allocating it from PSRAM if this is a
// slot that is not reserved statically. Returns false when PSRAM cannot spare
// it, which is how a machine with less memory ends up allowing fewer apps than
// the slot count would suggest.
//
// Once taken, the block is kept: an app slot is reused as apps come and go, and
// handing 500 KB back to the PSRAM heap only to ask for it again is how that
// heap gets fragmented over a long session.
bool fmrb_mempool_reserve(int32_t id)
{
    const int lazy = lazy_pool_reserve(id);
    if (lazy >= 0) {
        return lazy == 1;
    }
    if (fmrb_get_mempool_ptr(id)) {
        return true;
    }

    size_t size = fmrb_get_mempool_size(id);
    if (size == 0) {
        return false;
    }
#if DYN_POOL_COUNT > 0 || DYN_LARGE_POOL_COUNT > 0
    // Only an on-demand pool, ordinary or large, gets here: every other pool
    // with a size is static and was answered above.
    unsigned char **slot = NULL;
#if DYN_LARGE_POOL_COUNT > 0
    if (fmrb_mempool_is_user_large(id)) {
        slot = &g_mempool_large_dyn[id - POOL_ID_USER_APP_LARGE - FMRB_USER_APP_LARGE_STATIC_POOL_COUNT];
    }
#endif
#if DYN_POOL_COUNT > 0
    if (!slot) {
        slot = &g_mempool_dyn[id - POOL_ID_USER_APP0 - FMRB_USER_APP_STATIC_POOL_COUNT];
    }
#endif
    if (!slot) {
        return false;
    }

#ifdef CONFIG_IDF_TARGET_LINUX
    unsigned char *p = (unsigned char *)malloc(size);
#else
    unsigned char *p = (unsigned char *)heap_caps_aligned_alloc(8, size, MALLOC_CAP_SPIRAM);
#endif
    if (!p) {
        FMRB_LOGE(TAG, "Pool %d: no PSRAM for %zu bytes", (int)id, size);
        return false;
    }
    *slot = p;
    FMRB_LOGI(TAG, "Pool %d reserved from PSRAM: %zu KB at %p", (int)id, size / 1024, p);
    return true;
#else
    return false;
#endif
}

// The pools that are not paged keep their memory once they have it, and do
// not grow.
void fmrb_mempool_release(int32_t id)
{
    (void)id;
}

void *fmrb_mempool_grow(int32_t id, size_t *size)
{
    (void)id;
    if (size) *size = 0;
    return NULL;
}

int fmrb_mempool_page_count(int32_t id)
{
    (void)id;
    return 0;
}

void fmrb_mempool_set_page_limit(int32_t id, int pages)
{
    (void)id;
    (void)pages;
}

int fmrb_mempool_page_limit(int32_t id)
{
    (void)id;
    return 0;
}

void fmrb_mempool_page_usage(int *used, int *total)
{
    if (used) *used = 0;
    if (total) *total = 0;
}
#endif

void* fmrb_get_mempool_app_ptr(int32_t no){
    if(no < 0 || no >= FMRB_USER_APP_COUNT)
    {
        return NULL;
    }
    return fmrb_get_mempool_ptr(no + POOL_ID_USER_APP0);
}

size_t fmrb_get_mempool_size(int32_t id){
    // Two runs of identically sized pools, the ordinary and the large ones;
    // only their ends have names, so they are matched as ranges rather than
    // case by case. An id in a run past this build's count has no size.
    if (id >= POOL_ID_USER_APP0 && id < POOL_ID_USER_APP0 + FMRB_USER_APP_POOL_COUNT) {
        return FMRB_MEM_POOL_SIZE_USER_APP;
    }
    if (id >= POOL_ID_USER_APP_LARGE && id < POOL_ID_USER_APP_LARGE + FMRB_USER_APP_LARGE_POOL_COUNT) {
        return FMRB_MEM_POOL_SIZE_USER_APP_LARGE;
    }
    switch(id){
        case POOL_ID_SYSTEM:
            return FMRB_MEM_POOL_SIZE_SYSTEM;
        case POOL_ID_KERNEL:
            return FMRB_MEM_POOL_SIZE_KERNEL;
        case POOL_ID_SYSTEM_APP:
            return FMRB_MEM_POOL_SIZE_SYSTEM_APP;
        case POOL_ID_SYSTEM_OVERLAY:
            return FMRB_MEM_POOL_SIZE_SYSTEM_OVERLAY;
        case POOL_ID_EDITOR_DOC:
            return FMRB_MEM_POOL_SIZE_EDITOR_DOC;
        case POOL_ID_TMPFS:
            return FMRB_MEM_POOL_SIZE_TMPFS;
        case POOL_ID_LOG_BUFFER:
            return FMRB_MEM_POOL_SIZE_LOG_BUFFER;
        default:
            return 0;
    }
}

bool fmrb_mempool_is_user_large(int32_t id){
    return id >= POOL_ID_USER_APP_LARGE &&
           id < POOL_ID_USER_APP_LARGE + FMRB_USER_APP_LARGE_POOL_COUNT;
}

static const char* fmrb_get_mempool_name(int32_t id){
    // Same run as above; the callers print the id next to the name, so the
    // slots do not each need one of their own.
    if (id >= POOL_ID_USER_APP0 && id < POOL_ID_USER_APP_LARGE) {
        return "USER_APP";
    }
    if (id >= POOL_ID_USER_APP_LARGE && id < POOL_ID_USER_APP_LARGE_END) {
        return "USER_LARGE";
    }
    switch(id){
        case POOL_ID_SYSTEM:     return "SYSTEM";
        case POOL_ID_KERNEL:     return "KERNEL";
        case POOL_ID_SYSTEM_APP:     return "SYSTEM_APP";
        case POOL_ID_SYSTEM_OVERLAY: return "SYS_OVERLAY";
        case POOL_ID_EDITOR_DOC: return "EDITOR_DOC";
        case POOL_ID_TMPFS:      return "TMPFS";
        case POOL_ID_LOG_BUFFER: return "LOG_BUFFER";
        default:                 return "UNKNOWN";
    }
}

void fmrb_mempool_print_ranges(void){
    FMRB_LOGI(TAG, "Memory Pool Address Ranges:");
    for(int32_t id = 0; id < POOL_ID_MAX; id++){
        void* pool = fmrb_get_mempool_ptr(id);
        size_t size = fmrb_get_mempool_size(id);
        if(pool == NULL && size > 0){
            FMRB_LOGI(TAG, "  %2d %-12s not taken yet (%zu bytes)",
                          (int)id, fmrb_get_mempool_name(id), size);
            continue;
        }
        FMRB_LOGI(TAG, "  %2d %-12s %p - %p (%zu bytes)",
                      (int)id,
                      fmrb_get_mempool_name(id),
                      pool,
                      (unsigned char*)pool + size,
                      size);
    }
}

void fmrb_mempool_check_pointer(const void* ptr){
    if(ptr == NULL){
        FMRB_LOGI(TAG, "Pointer check: NULL");
        return;
    }

    // Check memory pools
    for(int32_t id = 0; id < POOL_ID_MAX; id++){
        void* pool = fmrb_get_mempool_ptr(id);
        size_t size = fmrb_get_mempool_size(id);
        if(pool == NULL){
            continue;   // a pool that has no memory (yet)
        }
        if(ptr >= pool && ptr < (void*)((unsigned char*)pool + size)){
            FMRB_LOGI(TAG, "Pointer %p is in %s pool #%d [%p - %p]",
                          ptr,
                          fmrb_get_mempool_name(id),
                          (int)id,
                          pool,
                          (unsigned char*)pool + size);
            return;
        }
    }

    FMRB_LOGI(TAG, "Pointer %p is NOT in any memory pool (external memory or invalid)", ptr);
}
