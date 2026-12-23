/*
 * mruby-pico-aot: putting compiled methods in place of the marked ones of a
 * running mruby. Everything the platform has to give is in paot_port.
 */
#ifndef PAOT_BIND_H
#define PAOT_BIND_H

#include <mruby.h>

#include "paot_rt.h"

typedef struct {
    /* Seen by every loop; when it is not 0 a method ends at once and returns
     * nil. NULL: nothing stops one. */
    const volatile uint8_t *stop;
    /* One line of text: a method that stays Ruby and why, a difference found
     * by verifying. May be NULL. */
    void (*log)(const char *line);
    int64_t (*now_us)(void);     /* for the times of PicoAOT.stats; may be NULL */
    /* For paot_load_blob and paot_load_made: the code gets whole lines of code_align bytes
     * (a power of two up to 4096), and code_ready makes them fit to run. */
    uint32_t code_align;
    /* Where the CPU runs the code that is written at `code`: another address on
     * a CPU that reaches the memory by two buses. NULL: the same. A result of
     * NULL: the memory there cannot run code. */
    void *(*code_runs_at)(void *code, size_t size);
    bool (*code_ready)(void *code, size_t size);
    bool verify;                 /* run both and compare, from the start */
    bool count;                  /* count and time calls, from the start */
} paot_port;

/* Replaces the methods of `unit` whose classes exist. `unit` stays in use
 * until mrb_close, `port` is copied. Returns how many were replaced. May
 * raise NoMemoryError. */
int paot_attach(mrb_state *mrb, const paot_unit_desc *unit, const paot_port *port);

/* ---- compiled files (tools/paotblob) ------------------------------------- */

typedef struct {
    uint8_t magic[4];            /* "PAOT" */
    uint16_t abi;                /* PAOT_ABI */
    uint16_t cpu;                /* PAOT_CPU */
    uint64_t source_hash;        /* paot_hash() of the .rb */
    uint32_t source_size;
    uint32_t check;              /* the low half of paot_hash() of all after this header */
    uint32_t nrelocs;            /* uint32_t offsets of what the address is added to, first */
    uint32_t image_size;         /* the image, after them */
    uint32_t unit;               /* offset of the paot_unit_desc */
    uint32_t text;               /* a pointer below this offset is to code, the others are to data:
                                  * the two may be at different addresses. 0: it does not matter */
} paot_blob_head;

#if defined(__riscv) && __riscv_xlen == 32 && defined(__riscv_float_abi_single)
#define PAOT_CPU 1               /* RV32IMAFC, ilp32f */
#elif defined(__x86_64__)
#define PAOT_CPU 2
#elif defined(__XTENSA__) && defined(__XTENSA_WINDOWED_ABI__) && !defined(__XTENSA_SOFT_FLOAT__)
#define PAOT_CPU 3               /* ESP32-S3 */
#else
#define PAOT_CPU 0               /* nothing is made for it */
#endif

typedef enum {
    PAOT_B_OK,
    PAOT_B_BROKEN,               /* not a compiled file, or not whole */
    PAOT_B_ABI,                  /* made for another version of paot_rt.h */
    PAOT_B_CPU,
    PAOT_B_SOURCE,               /* made from another .rb */
    PAOT_B_NOMEM,
    PAOT_B_CODE                  /* code_runs_at or code_ready refused */
} paot_blob_error;

/* FNV-1a; start with h = PAOT_HASH_INIT */
#define PAOT_HASH_INIT 14695981039346656037ull
uint64_t paot_hash(uint64_t h, const void *p, size_t n);

/* Copies the code into the VM's own memory, where mrb_close (or dropping the
 * whole heap) gives it back, and attaches it. `blob` is not used afterwards.
 * *replaced, when not NULL, gets paot_attach's result. May raise. */
paot_blob_error paot_load_blob(mrb_state *mrb, const void *blob, size_t size,
                               uint64_t source_hash, uint32_t source_size,
                               const paot_port *port, int *replaced);
const char *paot_blob_error_text(paot_blob_error e);

/* The same for code this program has just made (paot_make): head is
 * paot_made's. Only NOMEM and CODE can come back. May raise. */
paot_blob_error paot_load_made(mrb_state *mrb, const uint32_t *head, const paot_port *port, int *replaced);

#endif
