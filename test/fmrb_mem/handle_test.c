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
    printf("fmrb_mem handles: 1000 rounds of scratch pools, 125 at once, 0 failures\n");
    return 0;
}
