/* Host test of est_add_region, Family mruby's addition to estalloc
   (lib/upstream/patch/picoruby-machine/lib/estalloc/estalloc.c,
   doc/vm_mem_pages): a pool takes regions of memory that are not next to it,
   hands out blocks from them, takes them back, counts them in its statistics,
   and never lets a block or a merge cross the end of a region. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "estalloc.h"

/* Family mruby's entries, not in upstream's header. */
int est_add_region(ESTALLOC *est, void *ptr, unsigned int size);
void est_take_usage(ESTALLOC *est, uint32_t *peak, uint32_t *largest,
                    uint32_t *last_fail, uint32_t *fails);

static int failures = 0;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)

#define POOL_BYTES   (64 * 1024)
#define REGION_BYTES (64 * 1024)

/* Three areas with a gap between them; the regions are added in the order
   high, low so one of them lies below the pool. */
static unsigned char g_mem[4 * POOL_BYTES] __attribute__((aligned(8)));
#define POOL_AT   (g_mem + 1 * POOL_BYTES)
#define LOW_AT    (g_mem + 0 * POOL_BYTES)
#define HIGH_AT   (g_mem + 3 * POOL_BYTES)

/* Which area a block [p, p+n) lies in: 0 pool, 1 low, 2 high, -1 none or
   across an end. */
static int area_of(const unsigned char *p, size_t n)
{
    const unsigned char *lo[3] = { POOL_AT, LOW_AT, HIGH_AT };
    for (int i = 0; i < 3; i++) {
        if (p >= lo[i] && p + n <= lo[i] + POOL_BYTES) return i;
    }
    return -1;
}

static void test_add_and_stats(void)
{
    ESTALLOC *est = est_init(POOL_AT, POOL_BYTES);
    est_take_statistics(est);
    const unsigned base_total = est->stat.total;
    const unsigned base_used = est->stat.used;
    const unsigned base_free = est->stat.free;
    CHECK(base_total == POOL_BYTES, "pool total %u", base_total);

    /* Refused: not aligned, too small. Nothing changes. */
    CHECK(est_add_region(est, HIGH_AT + 4, REGION_BYTES - 8) == -1, "misaligned region added");
    CHECK(est_add_region(est, HIGH_AT, 16) == -1, "16-byte region added");
    est_take_statistics(est);
    CHECK(est->stat.total == base_total, "a refused region changed the total");

    CHECK(est_add_region(est, HIGH_AT, REGION_BYTES) == 0, "high region");
    CHECK(est_add_region(est, LOW_AT, REGION_BYTES) == 0, "low region");
    est_take_statistics(est);
    CHECK(est->stat.total == POOL_BYTES + 2 * REGION_BYTES, "total with regions %u", est->stat.total);
    /* Each region costs its header and a sentinel, like the pool. */
    const unsigned region_overhead = REGION_BYTES - (est->stat.free - base_free) / 2;
    CHECK(est->stat.used + est->stat.free <= est->stat.total, "used + free over total");
    CHECK(region_overhead > 0 && region_overhead <= 64, "region overhead %u", region_overhead);
    CHECK(est->stat.used == base_used * 3, "used with two empty regions %u (one sentinel %u)",
          est->stat.used, base_used);
    CHECK(est->stat.max_free >= base_free, "largest free block %u", est->stat.max_free);
}

static void test_fill_and_give_back(void)
{
    ESTALLOC *est = est_init(POOL_AT, POOL_BYTES);
    est_add_region(est, HIGH_AT, REGION_BYTES);
    est_add_region(est, LOW_AT, REGION_BYTES);
    est_take_statistics(est);
    const unsigned empty_used = est->stat.used;
    const unsigned empty_free = est->stat.free;

    /* Fill everything with blocks of a few sizes; every block lies inside
       one area, and all three areas are used. */
    enum { MAXB = 4096 };
    static unsigned char *blocks[MAXB];
    static unsigned sizes[MAXB];
    int n = 0, in_area[3] = { 0, 0, 0 };
    unsigned want[] = { 24, 100, 700, 3000 };
    for (int round = 0; n < MAXB; round++) {
        unsigned sz = want[round % 4];
        unsigned char *p = est_malloc(est, sz);
        if (!p) {
            if (sz == 24) break;
            continue;
        }
        int a = area_of(p, sz);
        CHECK(a >= 0, "block %p of %u crosses an area end", (void *)p, sz);
        if (a >= 0) in_area[a]++;
        memset(p, (int)(n & 0xff), sz);
        blocks[n] = p;
        sizes[n] = sz;
        n++;
    }
    CHECK(in_area[0] > 0 && in_area[1] > 0 && in_area[2] > 0, "areas used %d %d %d",
          in_area[0], in_area[1], in_area[2]);
    /* The contents survive the neighbours' writes. */
    for (int i = 0; i < n; i++) {
        int bad = 0;
        for (unsigned k = 0; k < sizes[i]; k++) bad |= blocks[i][k] != (unsigned char)(i & 0xff);
        CHECK(!bad, "block %d overwritten", i);
        if (bad) break;
    }
    est_take_statistics(est);
    CHECK(est->stat.used > 3 * POOL_BYTES * 9 / 10, "used when full %u", est->stat.used);

    /* Grow some in place and by moving, then give everything back in an
       order that merges across what used to be neighbours. */
    for (int i = 0; i < n; i += 7) {
        unsigned char *q = est_realloc(est, blocks[i], sizes[i] * 2);
        if (q) {
            CHECK(area_of(q, sizes[i] * 2) >= 0, "realloc'd block crosses an area end");
            blocks[i] = q;
            sizes[i] *= 2;
        }
    }
    for (int i = 0; i < n; i += 2) est_free(est, blocks[i]);
    for (int i = 1; i < n; i += 2) est_free(est, blocks[i]);
    est_take_statistics(est);
    CHECK(est->stat.used == empty_used, "used after giving all back %u, empty %u",
          est->stat.used, empty_used);
    CHECK(est->stat.free == empty_free, "free after giving all back %u, empty %u",
          est->stat.free, empty_free);
    /* Three free blocks, one per area: merges stopped at the region ends. */
    CHECK(est->stat.max_free <= REGION_BYTES, "a free block larger than an area: %u",
          est->stat.max_free);
    uint32_t peak, largest, last_fail, fails;
    est_take_usage(est, &peak, &largest, &last_fail, &fails);
    CHECK(largest == est->stat.max_free, "usage largest %u, statistics %u", largest, est->stat.max_free);
    CHECK(peak > 3 * POOL_BYTES * 9 / 10, "peak %u", peak);
}

static void test_one_request_at_most_the_pool(void)
{
    ESTALLOC *est = est_init(POOL_AT, POOL_BYTES);
    est_add_region(est, HIGH_AT, REGION_BYTES);
    CHECK(est_malloc(est, POOL_BYTES + 1024) == NULL, "a request larger than the pool was granted");
    /* Two halves do not both fit in one area (its header and sentinel), so
       one comes from the pool and the other from the region. */
    void *a = est_malloc(est, POOL_BYTES / 2);
    void *b = est_malloc(est, POOL_BYTES / 2);
    CHECK(a && b, "two halves not granted");
    if (a && b) {
        int aa = area_of(a, POOL_BYTES / 2), ab = area_of(b, POOL_BYTES / 2);
        CHECK(aa >= 0 && ab >= 0 && aa != ab && aa + ab == 2, "halves in areas %d and %d", aa, ab);
    }
    est_free(est, a);
    est_free(est, b);
}

/* Random churn against a shadow: blocks never overlap and stay in an area. */
static void test_churn(void)
{
    ESTALLOC *est = est_init(POOL_AT, POOL_BYTES);
    est_add_region(est, LOW_AT, REGION_BYTES);
    est_add_region(est, HIGH_AT, REGION_BYTES);
    est_take_statistics(est);
    const unsigned empty_used = est->stat.used;
    enum { SLOTS = 600 };
    static unsigned char *p[SLOTS];
    static unsigned sz[SLOTS];
    memset(p, 0, sizeof p);
    srand(12345);
    for (int step = 0; step < 200000; step++) {
        int i = rand() % SLOTS;
        if (p[i]) {
            for (unsigned k = 0; k < sz[i]; k += 97) {
                if (p[i][k] != (unsigned char)i) { CHECK(0, "slot %d corrupted at step %d", i, step); return; }
            }
            if (rand() % 3 == 0) {
                unsigned nsz = 8 + (unsigned)(rand() % 2000);
                unsigned char *q = est_realloc(est, p[i], nsz);
                if (q) {
                    CHECK(area_of(q, nsz) >= 0, "realloc crosses an area end");
                    p[i] = q;
                    if (nsz > sz[i]) memset(q + sz[i], i & 0xff, nsz - sz[i]);
                    sz[i] = nsz;
                }
            } else {
                est_free(est, p[i]);
                p[i] = NULL;
            }
        } else {
            unsigned nsz = 8 + (unsigned)(rand() % (rand() % 10 == 0 ? 6000 : 200));
            unsigned char *q = est_malloc(est, nsz);
            if (q) {
                CHECK(area_of(q, nsz) >= 0, "malloc crosses an area end");
                memset(q, i & 0xff, nsz);
                p[i] = q;
                sz[i] = nsz;
            }
        }
    }
    for (int i = 0; i < SLOTS; i++) if (p[i]) est_free(est, p[i]);
    est_take_statistics(est);
    CHECK(est->stat.used == empty_used, "churn left %u used (empty %u)", est->stat.used, empty_used);
    CHECK(est->error_message == NULL, "statistics: %s", est->error_message);
}

int main(void)
{
    test_add_and_stats();
    test_fill_and_give_back();
    test_one_request_at_most_the_pool();
    test_churn();
    if (failures) {
        printf("est_region_test: %d failure(s)\n", failures);
        return 1;
    }
    printf("est_region_test: ok (regions: add, fill, give back, statistics, area ends, churn)\n");
    return 0;
}
