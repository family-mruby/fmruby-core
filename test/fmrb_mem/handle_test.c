/* Host test of the pool handles of components/fmrb_mem/fmrb_alloc.c
   (doc/editor_overflow): handles are int8_t, and pools made and destroyed per
   request (the editor's type inference) once ran the counter past 127. The
   handle went negative, the caller took it for a failure and freed the pool's
   memory while its node was still on the list. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fmrb_mem.h"

static unsigned char g_sys[FMRB_MEM_POOL_SIZE_SYSTEM] __attribute__((aligned(8)));
void *fmrb_get_mempool_ptr(int32_t id) { return id == POOL_ID_SYSTEM ? g_sys : NULL; }

static int failures = 0;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); failures++; } } while (0)

/* The page source of a growing user app pool (doc/vm_mem_pages P3): up to
   g_page_limit pages from the host heap, each one recorded. */
enum { MAX_TEST_PAGES = 8 };
static void *g_pages[MAX_TEST_PAGES];
static int g_page_count, g_page_limit, g_grow_calls;
static size_t g_last_need;
static enum FMRB_MEM_POOL_ID g_last_id;
static void *test_grow(enum FMRB_MEM_POOL_ID id, size_t need, size_t *page_size)
{
    g_grow_calls++;
    g_last_need = need;
    g_last_id = id;
    if (need > FMRB_MEM_PAGE_SIZE - 256 || g_page_count >= g_page_limit) return NULL;
    void *p = aligned_alloc(64, FMRB_MEM_PAGE_SIZE);
    memset(p, 0xA5, FMRB_MEM_PAGE_SIZE);   /* not zeroed, like a used page */
    g_pages[g_page_count++] = p;
    *page_size = FMRB_MEM_PAGE_SIZE;
    return p;
}

static int in_pages(const void *p)
{
    for (int i = 0; i < g_page_count; i++)
        if ((const char *)p >= (const char *)g_pages[i] && (const char *)p < (const char *)g_pages[i] + FMRB_MEM_PAGE_SIZE)
            return 1;
    return 0;
}

static void grow_test(void)
{
    CHECK(fmrb_mem_grow_max() == 0, "no growth before a grow function is set");
    fmrb_mem_set_grow_fn(test_grow);
    CHECK(fmrb_mem_grow_max() > FMRB_MEM_PAGE_SIZE / 16 * 14 && fmrb_mem_grow_max() < FMRB_MEM_PAGE_SIZE,
          "grow max %zu", fmrb_mem_grow_max());

    /* A system-like pool never asks for a page. */
    static unsigned char sys_like[32 * 1024] __attribute__((aligned(8)));
    fmrb_mem_handle_t sh = fmrb_mem_create_handle_quiet(sys_like, sizeof(sys_like), POOL_ID_EDITOR_DOC);
    g_page_limit = 4;
    CHECK(fmrb_malloc(sh, 64 * 1024) == NULL && g_grow_calls == 0, "a pool that is not an app's does not grow");
    fmrb_mem_destroy_handle(sh);

    /* An app pool of 64 KB that grows. */
    static unsigned char first[64 * 1024] __attribute__((aligned(8)));
    fmrb_mem_handle_t h = fmrb_mem_create_handle_quiet(first, sizeof(first), POOL_ID_USER_APP0);
    CHECK(h > 0, "app pool handle");
    fmrb_pool_stats_t st0;
    fmrb_mem_get_stats(h, &st0);

    CHECK(fmrb_malloc_no_grow(h, 100 * 1024) == NULL && g_grow_calls == 0, "no_grow does not grow");

    /* Blocks of 200 KB until 3 pages are in: each page holds a few. */
    enum { NB = 64, BS = 200 * 1024 };
    unsigned char *b[NB];
    int n = 0;
    while (n < NB) {
        b[n] = fmrb_malloc(h, BS);
        if (!b[n]) break;
        memset(b[n], (unsigned char)n, BS);
        n++;
    }
    CHECK(g_page_count == 4, "pages taken %d (want the limit, 4)", g_page_count);
    CHECK(g_last_id == POOL_ID_USER_APP0, "grow asked for pool %d", (int)g_last_id);
    CHECK(n >= 4 * (FMRB_MEM_PAGE_SIZE / BS) - 4, "%d blocks of 200 KB in 4 pages", n);
    int outside = 0;
    for (int i = 0; i < n; i++) if (!in_pages(b[i])) outside++;
    CHECK(outside == 0, "%d blocks outside the pages (the first 64 KB cannot hold one)", outside);

    fmrb_pool_stats_t st;
    CHECK(fmrb_mem_get_stats(h, &st) == 0, "stats of the grown pool");
    CHECK(st.total_size > st0.total_size + 4 * (FMRB_MEM_PAGE_SIZE - 1024),
          "total %zu counts the pages (was %zu)", st.total_size, st0.total_size);
    CHECK(st.used_size >= (size_t)n * BS, "used %zu", st.used_size);

    /* Contents intact, then free every other block and realloc into the gaps. */
    int bad = 0;
    for (int i = 0; i < n; i++)
        if (b[i][0] != (unsigned char)i || b[i][BS - 1] != (unsigned char)i) bad++;
    CHECK(bad == 0, "%d blocks overwritten", bad);
    for (int i = 0; i < n; i += 2) { fmrb_free(h, b[i]); b[i] = NULL; }
    int calls = g_grow_calls;
    unsigned char *r = fmrb_realloc(h, b[1], BS + 100);
    CHECK(r != NULL && r[0] == 1 && r[BS - 1] == 1, "realloc into a freed gap keeps the contents");
    CHECK(g_grow_calls == calls, "a realloc that fits does not grow");
    if (r) b[1] = r;

    /* A request no page can hold is refused without taking a page. */
    calls = g_grow_calls;
    CHECK(fmrb_malloc(h, fmrb_mem_grow_max() + 1) == NULL, "a request past the grow max is refused");
    CHECK(g_grow_calls == calls, "no page asked for it");

    /* The largest request: one fresh page holds it (TLSF rounds it up). */
    g_page_limit = 6;
    calls = g_page_count;
    void *largest = fmrb_malloc(h, fmrb_mem_grow_max());
    CHECK(largest != NULL && g_page_count == calls + 1 && in_pages(largest),
          "the grow max (%zu) fits a fresh page", fmrb_mem_grow_max());
    fmrb_free(h, largest);

    /* A realloc that has to grow: room for one more page. */
    g_page_limit = g_page_count + 1;
    unsigned char *big = fmrb_malloc(h, 1000 * 1024);
    CHECK(big != NULL && in_pages(big), "a 1000 KB block in the pages");
    if (big) {
        memset(big, 0x5A, 1000 * 1024);
        unsigned char *bigger = fmrb_realloc(h, big, 1100 * 1024);
        CHECK(bigger == NULL || (bigger[0] == 0x5A && bigger[1000 * 1024 - 1] == 0x5A), "realloc keeps the block");
        if (bigger) big = bigger;
        fmrb_free(h, big);
    }

    for (int i = 0; i < n; i++) fmrb_free(h, b[i]);
    fmrb_pool_stats_t st2;
    fmrb_mem_get_stats(h, &st2);
    CHECK(st2.used_size == 0 && st2.total_size == st2.free_size, "all free again: used %zu", st2.used_size);
    CHECK(fmrb_mem_check(h) == 0, "pool consistent");
    CHECK(fmrb_mem_destroy_handle(h) == 0, "destroy the grown pool");
    for (int i = 0; i < g_page_count; i++) free(g_pages[i]);
    g_page_count = 0;
    fmrb_mem_set_grow_fn(NULL);
}

int main(void)
{
    fmrb_mem_init();   /* the system pool, handle 1 */

    /* A long-lived pool that stays across the churn. */
    static unsigned char doc[256 * 1024] __attribute__((aligned(8)));
    fmrb_mem_handle_t doc_h = fmrb_mem_create_handle(doc, sizeof(doc), POOL_ID_EDITOR_DOC);
    CHECK(doc_h > 0, "doc pool handle %d", doc_h);

    /* What the editor does per request: a scratch pool carved out of the
       document pool, made, used and destroyed -- far more than 127 times. */
    for (int i = 0; i < 1000; i++) {
        size_t want = 8 * 1024;
        void *block = fmrb_malloc(doc_h, want);
        CHECK(block != NULL, "round %d: block", i);
        fmrb_mem_handle_t s = fmrb_mem_create_handle_quiet(block, want, POOL_ID_EDITOR_DOC);
        CHECK(s > 0, "round %d: scratch handle %d", i, s);
        CHECK(s != doc_h && s != 1, "round %d: scratch handle %d collides with a live one", i, s);
        void *p = fmrb_malloc(s, 100);
        CHECK(p != NULL && (char *)p > (char *)block && (char *)p < (char *)block + want,
              "round %d: allocation not from the scratch pool", i);
        memset(p, 'x', 100);
        if (s > 0) CHECK(fmrb_mem_destroy_handle(s) == 0, "round %d: destroy", i);
        fmrb_free(doc_h, block);

        /* The freed block is the document's again: writing over it must not
           reach the pool list (it did when a node was left behind). */
        char *text = fmrb_malloc(doc_h, want);
        CHECK(text != NULL, "round %d: text", i);
        if (text) { memset(text, 'L', want); fmrb_free(doc_h, text); }
        fmrb_pool_stats_t st;
        CHECK(fmrb_mem_get_stats(doc_h, &st) == 0, "round %d: stats of the doc pool", i);
        CHECK(fmrb_sys_mem_get_stats(&st) == 0, "round %d: stats of the system pool", i);
        if (failures > 10) break;
    }

    /* largest_free: the biggest one piece, which is what the editor sizes its
       scratch block by once a small allocation has split the free space. */
    {
        fmrb_pool_stats_t st0;
        CHECK(fmrb_mem_get_stats(doc_h, &st0) == 0, "stats of the empty doc pool");
        CHECK(st0.largest_free == st0.free_size, "empty pool is one piece: largest %zu of %zu",
              st0.largest_free, st0.free_size);
        void *a = fmrb_malloc(doc_h, 100 * 1024);
        void *b = fmrb_malloc(doc_h, 64);
        CHECK(a && b, "two blocks");
        fmrb_free(doc_h, a);
        fmrb_pool_stats_t st1;
        CHECK(fmrb_mem_get_stats(doc_h, &st1) == 0, "stats of the split pool");
        CHECK(st1.free_blocks == 2 && st1.largest_free < st1.free_size,
              "split pool: %d free blocks, largest %zu of %zu",
              (int)st1.free_blocks, st1.largest_free, st1.free_size);
        void *c = fmrb_malloc(doc_h, st1.largest_free - st1.largest_free / 16);
        CHECK(c != NULL, "just under the largest block (%zu) is granted", st1.largest_free);
        fmrb_free(doc_h, c);
        fmrb_free(doc_h, b);
    }

    grow_test();

    /* Every handle taken: creation fails cleanly and leaves the list alone. */
    enum { N = 200 };
    static unsigned char many[N][16 * 1024] __attribute__((aligned(8)));
    fmrb_mem_handle_t hs[N];
    int made = 0, refused = 0;
    for (int i = 0; i < N; i++) {
        hs[i] = fmrb_mem_create_handle_quiet(many[i], sizeof(many[i]), POOL_ID_EDITOR_DOC);
        if (hs[i] > 0) made++; else refused++;
    }
    CHECK(made == 127 - 2, "made %d pools beside the 2 live ones (want 125)", made);
    CHECK(refused == N - made, "refused %d", refused);
    for (int i = 0; i < N; i++) {
        if (hs[i] > 0) CHECK(fmrb_mem_destroy_handle(hs[i]) == 0, "destroy %d", hs[i]);
    }
    fmrb_pool_stats_t st;
    CHECK(fmrb_mem_get_stats(doc_h, &st) == 0, "doc pool after the full run");
    fmrb_mem_handle_t again = fmrb_mem_create_handle_quiet(many[0], sizeof(many[0]), POOL_ID_EDITOR_DOC);
    CHECK(again > 0, "a handle after they are given back: %d", again);

    if (failures) { printf("fmrb_mem handles: %d failures\n", failures); return 1; }
    printf("fmrb_mem handles: 1000 rounds of scratch pools, 125 at once, a pool that grows by pages, 0 failures\n");
    return 0;
}
