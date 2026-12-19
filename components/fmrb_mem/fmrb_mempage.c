// Page allocator over one arena (fmrb_mempage.h, doc/vm_mem_pages).
#include "fmrb_mempage.h"

// Bits first..first+n-1 set. n is 1..32 and first + n <= 32.
static uint32_t run_mask(int first, int n)
{
    uint32_t m = (n >= 32) ? 0xFFFFFFFFu : ((1u << n) - 1u);
    return m << first;
}

bool fmrb_mempage_init(fmrb_mempage_arena_t *a, void *base, size_t page_size, int page_count)
{
    if (!a || !base || page_size == 0 || page_count <= 0 || page_count > FMRB_MEMPAGE_MAX_PAGES) {
        return false;
    }
    a->base = (unsigned char *)base;
    a->page_size = page_size;
    a->used = 0;
    a->page_count = (uint8_t)page_count;
    return true;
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
        if ((a->used & m) == 0) {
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
    return a->base + (size_t)i * a->page_size;
}

int fmrb_mempage_index_of(const fmrb_mempage_arena_t *a, const void *p)
{
    if (!a || !a->base) {
        return -1;
    }
    const uintptr_t lo = (uintptr_t)a->base;
    const uintptr_t at = (uintptr_t)p;
    if (at < lo) {
        return -1;
    }
    const uintptr_t i = (at - lo) / a->page_size;
    return (i < a->page_count) ? (int)i : -1;
}

int fmrb_mempage_used_count(const fmrb_mempage_arena_t *a)
{
    return a ? __builtin_popcount(a->used) : 0;
}
