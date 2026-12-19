// Page allocator over one arena (fmrb_mempage.h, doc/vm_mem_pages).
#include "fmrb_mempage.h"

// Bits first..first+n-1 set. n is 1..32 and first + n <= 32.
static uint32_t run_mask(int first, int n)
{
    uint32_t m = (n >= 32) ? 0xFFFFFFFFu : ((1u << n) - 1u);
    return m << first;
}

static unsigned char *page_addr(const fmrb_mempage_arena_t *a, int i)
{
    if (i < a->arena_pages) {
        return a->base + (size_t)i * a->page_size;
    }
    return (unsigned char *)a->added[i - a->arena_pages];
}

// Pages first..first+n-1 are one block of memory. Always so in the arena;
// added pages only when they were added together.
static bool run_contiguous(const fmrb_mempage_arena_t *a, int first, int n)
{
    if (first + n <= a->arena_pages) {
        return true;
    }
    for (int i = first; i + 1 < first + n; i++) {
        if (page_addr(a, i) + a->page_size != page_addr(a, i + 1)) {
            return false;
        }
    }
    return true;
}

bool fmrb_mempage_init(fmrb_mempage_arena_t *a, void *base, size_t page_size, int page_count)
{
    if (!a || !base || page_size == 0 || page_count <= 0 || page_count > FMRB_MEMPAGE_MAX_PAGES) {
        return false;
    }
    a->base = (unsigned char *)base;
    a->page_size = page_size;
    a->added = NULL;
    a->used = 0;
    a->page_count = (uint8_t)page_count;
    a->arena_pages = (uint8_t)page_count;
    return true;
}

int fmrb_mempage_add(fmrb_mempage_arena_t *a, void **table, void *mem, int n)
{
    if (!a || !a->base || !table || !mem || n <= 0 ||
        a->page_count + n > FMRB_MEMPAGE_MAX_PAGES) {
        return -1;
    }
    a->added = table;
    const int first = a->page_count;
    for (int k = 0; k < n; k++) {
        table[first - a->arena_pages + k] = (unsigned char *)mem + (size_t)k * a->page_size;
    }
    a->page_count = (uint8_t)(first + n);
    return first;
}

int fmrb_mempage_alloc(fmrb_mempage_arena_t *a, int n, bool from_back)
{
    if (!a || n <= 0 || n > a->page_count) {
        return -1;
    }
    const int last_start = a->page_count - n;
    for (int k = 0; k <= last_start; k++) {
        const int first = from_back ? last_start - k : k;
        const uint32_t m = run_mask(first, n);
        if ((a->used & m) == 0 && run_contiguous(a, first, n)) {
            a->used |= m;
            return first;
        }
    }
    return -1;
}

bool fmrb_mempage_free(fmrb_mempage_arena_t *a, int first, int n)
{
    if (!a || n <= 0 || first < 0 || first + n > a->page_count) {
        return false;
    }
    const uint32_t m = run_mask(first, n);
    if ((a->used & m) != m) {
        return false;
    }
    a->used &= ~m;
    return true;
}

void *fmrb_mempage_addr(const fmrb_mempage_arena_t *a, int i)
{
    if (!a || i < 0 || i >= a->page_count) {
        return NULL;
    }
    return page_addr(a, i);
}

int fmrb_mempage_index_of(const fmrb_mempage_arena_t *a, const void *p)
{
    if (!a || !a->base) {
        return -1;
    }
    const uintptr_t at = (uintptr_t)p;
    const uintptr_t lo = (uintptr_t)a->base;
    if (at >= lo) {
        const uintptr_t i = (at - lo) / a->page_size;
        if (i < a->arena_pages) {
            return (int)i;
        }
    }
    for (int i = a->arena_pages; i < a->page_count; i++) {
        const uintptr_t start = (uintptr_t)page_addr(a, i);
        if (at >= start && at - start < a->page_size) {
            return i;
        }
    }
    return -1;
}

int fmrb_mempage_used_count(const fmrb_mempage_arena_t *a)
{
    return a ? __builtin_popcount(a->used) : 0;
}

int fmrb_mempage_free_count(const fmrb_mempage_arena_t *a)
{
    return a ? a->page_count - __builtin_popcount(a->used) : 0;
}
