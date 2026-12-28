#pragma once

// A .fnl file: machine code of a C library, made on a PC by
// tools/native_lib/fnl.rb. This part only looks at bytes: is the file whole
// and for this machine, and put its addresses right. libc only, so that the
// host test (test/native_lib) runs the same code.
//
//   nlib_head_t | image | relocations (uint32_t each)
//
// The image is linked at 0: code first (text_size), then constants. A
// relocation is the offset of a pointer in the image; bit 0 set: of a RISC-V
// lui instruction. In ascending order, not overlapping.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "fmrb_nlib.h"

#define NLIB_CPU_NONE     0
#define NLIB_CPU_ESP32P4  1
#define NLIB_CPU_ESP32S3  2
#define NLIB_CPU_X86_64   3

#define NLIB_IMAGE_MAX (4u * 1024 * 1024)
#define NLIB_STACK_MAX (64u * 1024)

typedef struct {
    char magic[4];          // "FNL" and 1, the version of this struct
    uint16_t api;           // FMRB_NLIB_API
    uint16_t cpu;           // NLIB_CPU_*
    uint32_t image_size;    // a multiple of 8
    uint32_t text_size;
    uint32_t relocs;        // how many
    uint32_t funcs;         // offset of the fmrb_nlib_func_t list
    uint32_t nfuncs;
    uint32_t host;          // offset of the pointer to the host's table
    uint32_t stack;         // the most a call takes, in bytes
    uint32_t reserved;      // 0
    uint64_t hash;          // of all other bytes of the file (nlib_hash)
} nlib_head_t;
_Static_assert(sizeof(nlib_head_t) == 48, "the head of a .fnl");

typedef enum {
    NLIB_OK = 0,
    NLIB_NO_CPU,            // this build cannot run code from a file
    NLIB_NO_FILE,
    NLIB_READ,
    NLIB_NOT_FNL,
    NLIB_API,
    NLIB_CPU,
    NLIB_SHORT,             // the file's size is not what the head says
    NLIB_HEAD,              // a value in the head that cannot be
    NLIB_HASH,
    NLIB_RELOC,
    NLIB_FUNCS,
    NLIB_NO_PSRAM,
    NLIB_EXEC,              // the memory cannot be made to run code
    NLIB_FULL,              // too many different libraries are open
    NLIB_STOPPED,           // the app was told to end
} nlib_status_t;

const char *nlib_status_text(nlib_status_t s);

// FNV-1a, 64 bits. h: NLIB_HASH_INIT, or the hash of what came before
#define NLIB_HASH_INIT 14695981039346656037ull
uint64_t nlib_hash(uint64_t h, const void *p, size_t n);
// The hash of the head without its hash member, where the file's begins
uint64_t nlib_head_hash(const nlib_head_t *h);

// Every value of the head; after this the sizes and offsets can be used.
nlib_status_t nlib_head_check(const nlib_head_t *h, uint16_t cpu, uint64_t file_size);

// Apply relocations [first, first + n) of a head that was checked. The image
// is written at code and runs at runs (the ESP32-S3 has two addresses for the
// same memory); both on a page of 4096. *end: 0 before the first call.
nlib_status_t nlib_relocate(const nlib_head_t *h, uint8_t *code, const uint8_t *runs,
                            const uint32_t *relocs, size_t n, uint32_t *end);

// Set the host's table and check the list of functions, after all relocations
nlib_status_t nlib_finish(const nlib_head_t *h, uint8_t *code, const uint8_t *runs,
                          const fmrb_nlib_host_t *host, const fmrb_nlib_func_t **funcs);

// "ii>s": how many arguments, or -1 when it is not such a text. types in
// arg[], '0'..'9' of h and x in kind[]; the result is the last one (arg[n]).
int nlib_types(const char *types, char arg[FMRB_NLIB_ARGS + 1], uint8_t kind[FMRB_NLIB_ARGS + 1]);
