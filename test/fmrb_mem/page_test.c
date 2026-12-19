/* Host test of the page allocator of components/fmrb_mem/fmrb_mempage.c
   (doc/vm_mem_pages): first fit from either end, give back, address lookup,
   and the placement rule the app pools rely on -- single pages from the back,
   runs from the front -- never refusing a mix of apps the pool ids allow. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fmrb_mempage.h"

static int failures = 0;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)

static unsigned char g_arena[9 * 64] __attribute__((aligned(8)));

static void test_basics(void)
{
    fmrb_mempage_arena_t a;
    CHECK(!fmrb_mempage_init(&a, g_arena, 64, 0), "0 pages accepted");
    CHECK(!fmrb_mempage_init(&a, g_arena, 64, FMRB_MEMPAGE_MAX_PAGES + 1), "33 pages accepted");
    CHECK(!fmrb_mempage_init(&a, g_arena, 0, 4), "page size 0 accepted");
    CHECK(fmrb_mempage_init(&a, g_arena, 64, 9), "init");
    CHECK(fmrb_mempage_used_count(&a) == 0, "fresh arena has pages in use");

    CHECK(fmrb_mempage_alloc(&a, 2, false) == 0, "first run not at 0");
    CHECK(fmrb_mempage_alloc(&a, 1, true) == 8, "first single from the back not at 8");
    CHECK(fmrb_mempage_alloc(&a, 1, false) == 2, "first single from the front not at 2");
    CHECK(fmrb_mempage_alloc(&a, 3, false) == 3, "run of 3 not at 3");
    CHECK(fmrb_mempage_used_count(&a) == 7, "used count %d", fmrb_mempage_used_count(&a));
    /* Pages 6 and 7 are left: a run of 3 does not fit, one of 2 does. */
    CHECK(fmrb_mempage_alloc(&a, 3, false) == -1, "run of 3 fitted in 2 pages");
    CHECK(fmrb_mempage_alloc(&a, 2, true) == 6, "run of 2 from the back not at 6");
    CHECK(fmrb_mempage_alloc(&a, 1, false) == -1, "full arena gave a page");

    /* Giving back: only what is in use, only inside the arena. */
    CHECK(!fmrb_mempage_free(&a, 8, 2), "free past the end accepted");
    CHECK(!fmrb_mempage_free(&a, -1, 1), "free before the start accepted");
    CHECK(fmrb_mempage_free(&a, 3, 3), "free run of 3");
    CHECK(!fmrb_mempage_free(&a, 4, 1), "double free accepted");
    CHECK(!fmrb_mempage_free(&a, 2, 2), "free of a range half free accepted");
    CHECK(fmrb_mempage_used_count(&a) == 6, "used count after free %d", fmrb_mempage_used_count(&a));
    CHECK(fmrb_mempage_alloc(&a, 3, true) == 3, "freed run not found again");

    /* Address and back. */
    CHECK(fmrb_mempage_addr(&a, 0) == g_arena, "page 0 address");
    CHECK(fmrb_mempage_addr(&a, 5) == g_arena + 5 * 64, "page 5 address");
    CHECK(fmrb_mempage_addr(&a, 9) == NULL, "page past the end has an address");
    CHECK(fmrb_mempage_index_of(&a, g_arena) == 0, "index of the base");
    CHECK(fmrb_mempage_index_of(&a, g_arena + 5 * 64 + 63) == 5, "index of a page's last byte");
    CHECK(fmrb_mempage_index_of(&a, g_arena + 9 * 64) == -1, "index past the end");
    CHECK(fmrb_mempage_index_of(&a, g_arena - 1) == -1, "index before the start");

    /* 32 pages: the whole word. */
    static unsigned char big[32 * 8] __attribute__((aligned(8)));
    CHECK(fmrb_mempage_init(&a, big, 8, 32), "init 32");
    CHECK(fmrb_mempage_alloc(&a, 32, false) == 0, "run of all 32");
    CHECK(fmrb_mempage_free(&a, 0, 32), "free all 32");
    CHECK(fmrb_mempage_alloc(&a, 1, true) == 31, "single from the back of 32");
}

/* The app pools as fmrb_mempool.c lays them on the arena: 5 app slots, an
   ordinary pool is one page taken from the back, a large one (at most 2 at a
   time) two pages from the front, and the arena is the sum of every pool,
   9 pages. Whatever order apps come and go in, a spawn the pool ids allow
   must find its pages. */
static void test_app_pool_mix(void)
{
    enum { SLOTS = 5, LARGE_MAX = 2, PAGES = 9 };
    fmrb_mempage_arena_t a;
    CHECK(fmrb_mempage_init(&a, g_arena, 64, PAGES), "init 9");
    int first[SLOTS], npages[SLOTS];
    for (int i = 0; i < SLOTS; i++) first[i] = -1;
    unsigned seed = 12345;
    int spawned = 0;
    for (int step = 0; step < 200000; step++) {
        seed = seed * 1103515245u + 12345u;
        int slot = (int)((seed >> 16) % SLOTS);
        if (first[slot] >= 0) {
            CHECK(fmrb_mempage_free(&a, first[slot], npages[slot]), "step %d: free", step);
            first[slot] = -1;
            continue;
        }
        int large_now = 0;
        for (int i = 0; i < SLOTS; i++) if (first[i] >= 0 && npages[i] == 2) large_now++;
        bool large = ((seed >> 8) & 1) && large_now < LARGE_MAX;
        int n = large ? 2 : 1;
        int got = fmrb_mempage_alloc(&a, n, !large);
        CHECK(got >= 0, "step %d: %s spawn refused with %d pages in use",
              step, large ? "large" : "ordinary", fmrb_mempage_used_count(&a));
        if (got < 0) break;
        first[slot] = got;
        npages[slot] = n;
        spawned++;
    }
    CHECK(spawned > 50000, "only %d spawns", spawned);
}

int main(void)
{
    test_basics();
    test_app_pool_mix();
    if (failures) {
        printf("fmrb_mem page_test: %d failure(s)\n", failures);
        return 1;
    }
    printf("fmrb_mem page_test: ok\n");
    return 0;
}
