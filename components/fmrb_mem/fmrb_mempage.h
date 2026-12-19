#pragma once

// A page allocator over one arena (doc/vm_mem_pages): the arena is cut into
// pages of one size, and a run of pages is handed out and given back whole.
// One bit per page says whether it is in use, so the bookkeeping is a word
// and a few fields whatever the page size. Nothing here allocates or locks:
// the arena is the caller's memory, and the caller serializes the calls.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The most pages an arena can have (the width of the in-use word).
#define FMRB_MEMPAGE_MAX_PAGES 32

typedef struct {
    unsigned char *base;
    size_t page_size;
    uint32_t used;        // bit i: page i is handed out
    uint8_t page_count;
} fmrb_mempage_arena_t;

/**
 * @brief Set up an arena of page_count pages of page_size bytes at base.
 *        All pages start free. Returns false for a count of 0 or above
 *        FMRB_MEMPAGE_MAX_PAGES, or a page size of 0.
 */
bool fmrb_mempage_init(fmrb_mempage_arena_t *a, void *base, size_t page_size, int page_count);

/**
 * @brief Take a run of n free pages in a row.
 *
 * First fit: from the front, the lowest run that fits; with from_back, the
 * highest. Returns the index of the run's first page, or -1 when no run of n
 * free pages exists.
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

#ifdef __cplusplus
}
#endif
