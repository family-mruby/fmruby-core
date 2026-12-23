/*
 * mruby-pico-aot: source to machine code in one call, with memory that comes
 * back whatever happens. For a program that makes the code when it needs it.
 *
 * Prism ends the program when an allocation gives NULL, so an allocator for it
 * must not return then. The one here (paot_pool_realloc) jumps out of
 * paot_make instead, and since it knows every block it gave, all of them can
 * go back at once. The program puts it in Prism's place of xmalloc and the
 * others for as long as paot_make runs.
 */
#ifndef PAOT_MAKE_H
#define PAOT_MAKE_H

#include <setjmp.h>

#include <stdbool.h>

#include "paot.h"

typedef struct paot_block paot_block;

typedef struct {
    /* Given by the program. realloc()'s ways, as paot_alloc */
    void *(*fn)(void *ud, void *p, size_t n);
    void *ud;
    const volatile uint8_t *stop;   /* paot_make gives up when it is not 0; may be NULL */
    void (*wait)(void);             /* a moment's sleep: only after paot_pool_take */
    size_t limit;                   /* bytes at a time; 0: none */
    /* Its own; 0 at first */
    paot_block *blocks;
    size_t now, peak;               /* bytes, with the pool's own of each block */
    uint32_t calls;
    jmp_buf out;
    bool armed;
    uint8_t why;
    volatile uint8_t busy, taken;
} paot_pool;

/* paot_alloc's fn, with the pool as ud. Does not return NULL to paot_make */
void *paot_pool_realloc(void *pool, void *p, size_t n);
void paot_pool_free(paot_pool *p);  /* every block */

/* For another task, about to delete the one that uses the pool: true when that
 * one is in no allocation and will never finish another (it waits instead).
 * Ask again after a while when false. Then the task may be deleted, and
 * paot_pool_untake gives the pool to the caller. */
bool paot_pool_take(paot_pool *p);
void paot_pool_untake(paot_pool *p);

typedef enum {
    PAOT_M_OK,                      /* methods may be 0: all were refused */
    PAOT_M_SYNTAX,                  /* not Ruby. Why is for Ruby's own compiler to tell: no notes */
    PAOT_M_NOMEM,
    PAOT_M_STOPPED
} paot_make_status;

typedef struct {
    uint32_t *head;                 /* nrelocs, image_size, unit; the relocations; the image. In the pool */
    size_t size;                    /* of all that */
    int32_t methods;
    int32_t refused;
    int64_t parse_us, compile_us, generate_us;  /* when now_us was given */
} paot_made;

/* consts, for the constants of other classes and files, may be NULL. `note` gets what was refused and why, and may be NULL. Afterwards made->head
 * is the pool's only block, or there is none. */
paot_make_status paot_make(paot_pool *pool, const uint8_t *src, size_t len, const paot_consts *consts, int64_t (*now_us)(void),
                           void (*note)(void *ud, const paot_note *n), void *ud, paot_made *made);

/* Is there anything to make? false: no mark, Prism is not worth starting */
bool paot_any_mark(const uint8_t *src, size_t len);

#endif
