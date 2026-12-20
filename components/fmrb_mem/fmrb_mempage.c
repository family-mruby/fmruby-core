// Page allocator over one arena (fmrb_mempage.h, doc/vm_mem_pages).
#include "fmrb_mempage.h"

static bool bit_get(const fmrb_mempage_arena_t *a, int i)
{
    return (a->used[i >> 5] >> (i & 31)) & 1u;
}

static void bit_put(fmrb_mempage_arena_t *a, int i, bool on)
{
    if (on) {
        a->used[i >> 5] |= 1u << (i & 31);
    } else {
        a->used[i >> 5] &= ~(1u << (i & 31));
    }
}

// Pages first..first+n-1 all free (want false) or all in use (want true).
static bool run_all(const fmrb_mempage_arena_t *a, int first, int n, bool want)
{
    for (int i = first; i < first + n; i++) {
        if (bit_get(a, i) != want) {
            return false;
        }
    }
    return true;
}

static int popcount_all(const fmrb_mempage_arena_t *a)
{
    int n = 0;
    for (int w = 0; w < FMRB_MEMPAGE_WORDS; w++) {
        n += __builtin_popcount(a->used[w]);
    }
    return n;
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
    for (int w = 0; w < FMRB_MEMPAGE_WORDS; w++) {
        a->used[w] = 0;
    }
    a->page_count = (uint16_t)page_count;
    a->arena_pages = (uint16_t)page_count;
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
    a->page_count = (uint16_t)(first + n);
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
        if (run_all(a, first, n, false) && run_contiguous(a, first, n)) {
            for (int i = first; i < first + n; i++) {
                bit_put(a, i, true);
            }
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
    if (!run_all(a, first, n, true)) {
        return false;
    }
    for (int i = first; i < first + n; i++) {
        bit_put(a, i, false);
    }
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
    return a ? popcount_all(a) : 0;
}

int fmrb_mempage_free_count(const fmrb_mempage_arena_t *a)
{
    return a ? a->page_count - popcount_all(a) : 0;
}

bool fmrb_mempage_in_use(const fmrb_mempage_arena_t *a, int i)
{
    return a && i >= 0 && i < a->page_count && bit_get(a, i);
}
