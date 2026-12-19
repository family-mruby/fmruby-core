/* Host test of the page allocator of components/fmrb_mem/fmrb_mempage.c
   (doc/vm_mem_pages): first fit from either end, give back, address lookup,
   and the placement rule the app pools rely on -- single pages from the back,
   runs from the front -- never refusing a mix of apps the pool ids allow. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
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
   ordinary pool is one page, a large one (at most 2 at a time) two pages,
   and the arena is the sum of every pool, 9 pages. Whatever order apps come
   and go in, a spawn the pool ids allow must find its pages. Every reachable
   arrangement is visited (a state is the pages in use plus where the large
   runs start); with single pages from the back it holds, and the test
   checks that it does not with everything from the front -- three ordinary
   apps on pages 0, 2 and 4 and a large one on 6-7 leave no run of two. */
enum { MIX_SLOTS = 5, MIX_LARGE_MAX = 2, MIX_PAGES = 9 };
static unsigned char g_seen[1 << (2 * MIX_PAGES)];

/* Returns the number of states visited, or -1 when a spawn was refused. */
static int explore(uint32_t used, uint32_t large_at, bool singles_from_back)
{
    const uint32_t key = used | (large_at << MIX_PAGES);
    if (g_seen[key]) return 0;
    g_seen[key] = 1;
    const int nl = __builtin_popcount(large_at);
    const int apps = __builtin_popcount(used) - nl;
    int count = 1;
    if (apps < MIX_SLOTS) {
        for (int n = 1; n <= 2; n++) {
            if (n == 2 && nl >= MIX_LARGE_MAX) continue;
            fmrb_mempage_arena_t a;
            fmrb_mempage_init(&a, g_arena, 64, MIX_PAGES);
            a.used = used;
            const int f = fmrb_mempage_alloc(&a, n, singles_from_back && n == 1);
            if (f < 0) return -1;
            const int c = explore(a.used, n == 2 ? (large_at | (1u << f)) : large_at, singles_from_back);
            if (c < 0) return -1;
            count += c;
        }
    }
    for (int i = 0; i < MIX_PAGES; i++) {
        if (large_at & (1u << i)) {
            const int c = explore(used & ~(3u << i), large_at & ~(1u << i), singles_from_back);
            if (c < 0) return -1;
            count += c;
        } else if ((used & (1u << i)) && !(i > 0 && (large_at & (1u << (i - 1))))) {
            const int c = explore(used & ~(1u << i), large_at, singles_from_back);
            if (c < 0) return -1;
            count += c;
        }
    }
    return count;
}

static void test_app_pool_mix(void)
{
    memset(g_seen, 0, sizeof(g_seen));
    const int states = explore(0, 0, true);
    CHECK(states > 0, "a spawn the pool ids allow was refused (singles from the back)");
    memset(g_seen, 0, sizeof(g_seen));
    CHECK(explore(0, 0, false) < 0, "everything from the front never refused: the test lost its teeth");
    printf("fmrb_mem page_test: %d arrangements of the app pools, none refused\n", states);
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
