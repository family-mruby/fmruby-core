#pragma once

// A page allocator over one arena (doc/vm_mem_pages): the arena is cut into
// pages of one size, and a run of pages is handed out and given back whole.
// One bit per page says whether it is in use, so the bookkeeping is a word
// (a few hundred bytes on the hosted builds) and a few fields whatever the
// page size. Nothing here allocates or locks: the arena is the caller's
// memory, and the caller serializes the calls.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The most pages an arena can have (the bits of the in-use words). One word
// on the boards and the simulation. The hosted builds (the browser and the
// native program) take pages from a heap that is not the limit, and an app
// there may grow without a page limit (.app.toml unlimited_memory), so their
// table is long enough for every page the browser's 1 GB of wasm memory holds.
#ifdef FMRB_PLATFORM_HOSTED
#define FMRB_MEMPAGE_MAX_PAGES 1024
#else
#define FMRB_MEMPAGE_MAX_PAGES 32
#endif
#define FMRB_MEMPAGE_WORDS ((FMRB_MEMPAGE_MAX_PAGES + 31) / 32)

// Pages 0..arena_pages-1 are the arena, one block at base. Pages added later
// (fmrb_mempage_add) come after them and may lie anywhere; their addresses
// are in the caller's table.
typedef struct {
    unsigned char *base;
    size_t page_size;
    void **added;         // addresses of the added pages, NULL until one is added
    uint32_t used[FMRB_MEMPAGE_WORDS];  // bit i % 32 of word i / 32: page i is handed out
    uint16_t page_count;  // the arena's pages and the added ones
    uint16_t arena_pages;
} fmrb_mempage_arena_t;

/**
 * @brief Set up an arena of page_count pages of page_size bytes at base.
 *        All pages start free. Returns false for a count of 0 or above
 *        FMRB_MEMPAGE_MAX_PAGES, or a page size of 0.
 */
bool fmrb_mempage_init(fmrb_mempage_arena_t *a, void *base, size_t page_size, int page_count);

/**
 * @brief Add n pages of memory at mem (n * page_size bytes in one block, kept
 *        by the caller) after the pages the arena has. They start free.
 *
 * table is the caller's array of FMRB_MEMPAGE_MAX_PAGES addresses, the same
 * one on every call; it holds the added pages' addresses. Returns the index of
 * the first added page, or -1 when the in-use words have no room for n more.
 */
int fmrb_mempage_add(fmrb_mempage_arena_t *a, void **table, void *mem, int n);

/**
 * @brief Take a run of n free pages in a row, one block of memory.
 *
 * First fit: from the front, the lowest run that fits; with from_back, the
 * highest. A run is pages next to each other in the table and in memory: in
 * the arena always, among added pages only inside one fmrb_mempage_add.
 * Returns the index of the run's first page, or -1 when no run of n free
 * pages exists.
 */
int fmrb_mempage_alloc(fmrb_mempage_arena_t *a, int n, bool from_back);

/**
 * @brief Give back the n pages starting at first. Returns false (and changes
 *        nothing) when the range is outside the arena or any of its pages is
 *        not in use.
 */
bool fmrb_mempage_free(fmrb_mempage_arena_t *a, int first, int n);

/** @brief Address of page i, or NULL when i is outside the arena. */
void *fmrb_mempage_addr(const fmrb_mempage_arena_t *a, int i);

/** @brief The page an address falls in, or -1 when it is outside the arena. */
int fmrb_mempage_index_of(const fmrb_mempage_arena_t *a, const void *p);

/** @brief Number of pages in use. */
int fmrb_mempage_used_count(const fmrb_mempage_arena_t *a);

/** @brief Number of free pages (the arena's and the added ones). */
int fmrb_mempage_free_count(const fmrb_mempage_arena_t *a);

/** @brief Whether page i is handed out (false outside the table). */
bool fmrb_mempage_in_use(const fmrb_mempage_arena_t *a, int i);

#ifdef __cplusplus
}
#endif
