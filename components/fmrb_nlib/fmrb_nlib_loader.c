// The registry of loaded libraries (fmrb_nlib_loader.h).
//
// One flag guards the table, held for a few instructions and at most one
// allocation, never while a file is read. An entry is LOADING while its app
// reads the file; another app that wants the same content waits for it. An app
// killed while it loads leaves a LOADING entry that only it uses, which
// fmrb_nlib_app_ended drops; the one that waited then loads it itself.
#include <string.h>

#include "fmrb_attr.h"
#include "fmrb_hal_file.h"
#include "fmrb_limits.h"
#include "fmrb_log.h"
#include "fmrb_rtos.h"

#include "fmrb_nlib_loader.h"
#include "nlib_exec.h"

static const char *TAG = "nlib";

#define MAX_CODES 8

typedef enum { FREE = 0, LOADING, READY } state_t;

struct fmrb_nlib_code {
    nlib_head_t head;
    state_t state;
    uint8_t *code;
    const uint8_t *runs;
    const fmrb_nlib_func_t *funcs;
    uint16_t uses[FMRB_MAX_APPS];
};

// In PSRAM, and so is the flag: a mutex would be in internal RAM
FMRB_EXT_RAM_BSS_ATTR static fmrb_nlib_code_t s_codes[MAX_CODES];
FMRB_EXT_RAM_BSS_ATTR static uint32_t s_busy;

void fmrb_nlib_hold(void)
{
    // Compare-exchange, as the firmware has it already: on the S3 each kind of
    // atomic is a function in internal RAM
    uint32_t none = 0;
    while (!__atomic_compare_exchange_n(&s_busy, &none, 1u, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
        fmrb_task_delay(1);
        none = 0;
    }
}

void fmrb_nlib_release(void)
{
    __atomic_store_n(&s_busy, 0u, __ATOMIC_RELEASE);
}

static unsigned users(const fmrb_nlib_code_t *c)
{
    unsigned n = 0;
    for (int i = 0; i < FMRB_MAX_APPS; i++) n += c->uses[i];
    return n;
}

// Held. True when that was the last use and the memory went back
static bool drop(fmrb_nlib_code_t *c, int app, uint16_t n)
{
    c->uses[app] -= n;
    if (users(c)) return false;
    if (c->code) nlib_exec_free(c->code, c->head.image_size);
    memset(c, 0, sizeof(*c));
    return true;
}

static nlib_status_t read_all(fmrb_file_t f, void *p, size_t n)
{
    size_t got = 0;
    return fmrb_hal_file_read(f, p, n, &got) == FMRB_OK && got == n ? NLIB_OK : NLIB_READ;
}

// The rest of the file, into memory that only this task knows
static nlib_status_t load(fmrb_nlib_code_t *c, fmrb_file_t f, const fmrb_nlib_host_t *host)
{
    const nlib_head_t *h = &c->head;
    nlib_status_t s = read_all(f, c->code, h->image_size);
    if (s != NLIB_OK) return s;
    uint64_t hash = nlib_hash(nlib_head_hash(h), c->code, h->image_size);
    uint32_t relocs[64], end = 0;
    for (uint32_t done = 0; done < h->relocs;) {
        uint32_t n = h->relocs - done;
        if (n > 64) n = 64;
        s = read_all(f, relocs, n * 4);
        if (s != NLIB_OK) return s;
        hash = nlib_hash(hash, relocs, n * 4);
        s = nlib_relocate(h, c->code, c->runs, relocs, n, &end);
        // Which byte is wrong does not matter: a broken file has a wrong hash
        if (s != NLIB_OK) return s;
        done += n;
    }
    if (hash != h->hash) return NLIB_HASH;
    s = nlib_finish(h, c->code, c->runs, host, &c->funcs);
    if (s != NLIB_OK) return s;
    return nlib_exec_ready(c->code, h->image_size) ? NLIB_OK : NLIB_EXEC;
}

static nlib_status_t open_file(int app, const char *path, fmrb_file_t f, const fmrb_nlib_host_t *host,
                               bool (*stop)(void), fmrb_nlib_code_t **out)
{
    nlib_head_t head;
    uint32_t size = 0;
    if (fmrb_hal_file_size(f, &size) != FMRB_OK) return NLIB_READ;
    if (size < sizeof(head)) return NLIB_NOT_FNL;
    nlib_status_t s = read_all(f, &head, sizeof(head));
    if (s == NLIB_OK) s = nlib_head_check(&head, nlib_exec_cpu(), size);
    if (s != NLIB_OK) return s;

    fmrb_nlib_code_t *c;
    for (;;) {
        fmrb_nlib_code_t *same = NULL, *empty = NULL;
        fmrb_nlib_hold();
        for (int i = 0; i < MAX_CODES; i++) {
            if (s_codes[i].state == FREE) empty = empty ? empty : &s_codes[i];
            else if (memcmp(&s_codes[i].head, &head, sizeof(head)) == 0) same = &s_codes[i];
        }
        if (same && same->state == READY) {
            same->uses[app]++;
            const unsigned n = users(same);
            fmrb_nlib_release();
            FMRB_LOGI(TAG, "%s: shared, %u users", path, n);
            *out = same;
            return NLIB_OK;
        }
        if (!same) {
            c = empty;
            if (c) {
                c->code = nlib_exec_alloc(head.image_size, &c->runs);
                if (c->code) {
                    c->head = head;
                    c->uses[app] = 1;
                    c->state = LOADING;
                }
            }
            fmrb_nlib_release();
            if (!c) return NLIB_FULL;
            if (!c->code) return NLIB_NO_PSRAM;
            break;
        }
        fmrb_nlib_release();
        if (stop()) return NLIB_STOPPED;
        fmrb_task_delay(1);
    }

    s = load(c, f, host);
    fmrb_nlib_hold();
    if (s == NLIB_OK) c->state = READY;
    else drop(c, app, 1);
    fmrb_nlib_release();
    if (s != NLIB_OK) return s;
    FMRB_LOGI(TAG, "%s: loaded %u bytes at %p, 1 user", path, (unsigned)head.image_size, (void *)c->code);
    *out = c;
    return NLIB_OK;
}

nlib_status_t fmrb_nlib_open(int app, const char *path, const fmrb_nlib_host_t *host,
                             bool (*stop)(void), fmrb_nlib_code_t **out)
{
    if (nlib_exec_cpu() == NLIB_CPU_NONE || app < 0 || app >= FMRB_MAX_APPS) return NLIB_NO_CPU;
    fmrb_file_t f = NULL;
    if (fmrb_hal_file_open(path, FMRB_O_RDONLY, &f) != FMRB_OK) return NLIB_NO_FILE;
    const nlib_status_t s = open_file(app, path, f, host, stop, out);
    fmrb_hal_file_close(f);
    return s;
}

void fmrb_nlib_close(int app, fmrb_nlib_code_t *c)
{
    fmrb_nlib_hold();
    const uint64_t hash = c->head.hash;
    const bool gone = drop(c, app, 1);
    const unsigned n = gone ? 0 : users(c);
    fmrb_nlib_release();
    FMRB_LOGI(TAG, "library %08x: %u users%s", (unsigned)hash, n, gone ? ", freed" : "");
}

void fmrb_nlib_app_ended(int app)
{
    if (app < 0 || app >= FMRB_MAX_APPS) return;
    for (int i = 0; i < MAX_CODES; i++) {
        fmrb_nlib_code_t *c = &s_codes[i];
        fmrb_nlib_hold();
        const uint64_t hash = c->head.hash;
        const uint16_t had = c->state != FREE ? c->uses[app] : 0;
        const bool gone = had && drop(c, app, had);
        const unsigned n = gone ? 0 : users(c);
        fmrb_nlib_release();
        if (had) FMRB_LOGI(TAG, "library %08x: app %d ended, %u users%s", (unsigned)hash, app, n, gone ? ", freed" : "");
    }
}

const fmrb_nlib_func_t *fmrb_nlib_funcs(const fmrb_nlib_code_t *c, uint32_t *count)
{
    *count = c->head.nfuncs;
    return c->funcs;
}

uint32_t fmrb_nlib_stack(const fmrb_nlib_code_t *c)
{
    return c->head.stack;
}

bool fmrb_nlib_in_image(const fmrb_nlib_code_t *c, const void *p, size_t n)
{
    const uintptr_t at = (uintptr_t)p - (uintptr_t)c->code;
    return at < c->head.image_size && n <= c->head.image_size - at;
}
