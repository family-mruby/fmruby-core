// The loader of .fnl files (components/fmrb_nlib) on the host, under ASan and
// UBSan: the code it takes, the broken files it refuses, and who has the one
// copy. See run.rb.
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "fmrb_nlib_loader.h"
#include "nlib_exec.h"
#include "stub.h"

int g_read_ms;
_Thread_local int t_killed_at;
static bool s_no_memory;
static int s_allocs, s_live;

// nlib_exec_posix.c's, counted (--wrap)
uint8_t *__real_nlib_exec_alloc(size_t size, const uint8_t **runs);
void __real_nlib_exec_free(uint8_t *code, size_t size);
uint8_t *__wrap_nlib_exec_alloc(size_t size, const uint8_t **runs)
{
    if (s_no_memory) return NULL;
    s_allocs++;
    s_live++;
    return __real_nlib_exec_alloc(size, runs);
}
void __wrap_nlib_exec_free(uint8_t *code, size_t size)
{
    s_live--;
    __real_nlib_exec_free(code, size);
}

static void *h_alloc(size_t n) { return malloc(n); }
static void h_free(void *p) { free(p); }
static void h_log(const char *t) { (void)t; }
static int64_t h_now(void) { return 0; }
static int h_stop(void) { return 0; }
static const fmrb_nlib_host_t host = { FMRB_NLIB_API, sizeof(host), h_alloc, h_free, h_log, h_now, h_stop };
static volatile bool s_stop;
static bool stop(void) { return s_stop; }

static int s_failed;
#define CHECK(c) do { if (!(c)) { printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #c); s_failed++; } } while (0)

static const char *s_dir;
static const char *file(const char *name)
{
    static char path[2][512];
    static int turn;
    turn ^= 1;
    snprintf(path[turn], sizeof(path[0]), "%s/%s", s_dir, name);
    return path[turn];
}

static nlib_status_t open_as(int app, const char *path, fmrb_nlib_code_t **c)
{
    *c = NULL;
    return fmrb_nlib_open(app, path, &host, stop, c);
}

static void write_file(const uint8_t *p, size_t n)
{
    FILE *f = fopen(file("t.fnl"), "wb");
    fwrite(p, 1, n, f);
    fclose(f);
}

static nlib_status_t try_bytes(const uint8_t *p, size_t n)
{
    fmrb_nlib_code_t *c;
    write_file(p, n);
    const nlib_status_t s = open_as(1, file("t.fnl"), &c);
    if (s == NLIB_OK) fmrb_nlib_close(1, c);
    CHECK(s_live == 0);
    return s;
}

// The right hash for what the file says now: as a bad tool would write it
static nlib_status_t try_signed(uint8_t *p, size_t n)
{
    nlib_head_t h;
    memcpy(&h, p, sizeof(h));
    h.hash = nlib_hash(nlib_head_hash(&h), p + sizeof(h), n - sizeof(h));
    memcpy(p, &h, sizeof(h));
    return try_bytes(p, n);
}

static fmrb_nlib_fn func(const fmrb_nlib_code_t *c, const char *name)
{
    uint32_t n;
    const fmrb_nlib_func_t *f = fmrb_nlib_funcs(c, &n);
    for (uint32_t i = 0; i < n; i++) if (strcmp(f[i].name, name) == 0) return f[i].fn;
    return NULL;
}

static void test_calls(const char *good)
{
    fmrb_nlib_code_t *c;
    CHECK(open_as(1, good, &c) == NLIB_OK);
    fmrb_nlib_value_t a[8] = { { .i = 40 }, { .i = 2 } }, r = { 0 };
    CHECK(func(c, "add")(a, &r) == NULL && r.i == 42);
    a[0].s.p = (const uint8_t *)"abc";
    a[0].s.n = 3;
    CHECK(func(c, "twice")(a, &r) == NULL && r.s.n == 6 && memcmp(r.s.p, "abcabc", 6) == 0);
    free((void *)r.s.p);
    const char *e = func(c, "fail")(a, &r);
    CHECK(e && fmrb_nlib_in_image(c, e, strlen(e) + 1) && strcmp(e, "failed on purpose") == 0);
    CHECK(!fmrb_nlib_in_image(c, &r, 1) && !fmrb_nlib_in_image(c, e, SIZE_MAX));
    fmrb_nlib_close(1, c);
    CHECK(s_live == 0);
}

static void test_users(const char *good)
{
    fmrb_nlib_code_t *a, *b, *c;
    s_allocs = 0;
    CHECK(open_as(1, good, &a) == NLIB_OK && open_as(2, good, &b) == NLIB_OK && open_as(2, good, &c) == NLIB_OK);
    CHECK(a == b && b == c && s_allocs == 1 && s_live == 1);
    fmrb_nlib_app_ended(2);             // had two, and closed none
    CHECK(s_live == 1);
    fmrb_nlib_app_ended(3);             // had none
    CHECK(s_live == 1);
    fmrb_nlib_close(1, a);
    CHECK(s_live == 0);
    fmrb_nlib_app_ended(1);
    s_no_memory = true;
    CHECK(open_as(1, good, &a) == NLIB_NO_PSRAM && !a);
    s_no_memory = false;
    CHECK(open_as(1, file("none.fnl"), &a) == NLIB_NO_FILE);
    CHECK(open_as(FMRB_MAX_APPS, good, &a) != NLIB_OK && open_as(-1, good, &a) != NLIB_OK);
}

typedef struct {
    int app;
    const char *path;
    int killed_at;
    fmrb_nlib_code_t *code;
    nlib_status_t status;
} opener_t;

static void *opener(void *p)
{
    opener_t *o = p;
    t_killed_at = o->killed_at;
    o->status = open_as(o->app, o->path, &o->code);
    return NULL;
}

// Several at once, while reading takes its time: one load, no half-made copy
static void test_at_once(const char *good, const char *broken)
{
    pthread_t t[8];
    opener_t o[8];
    g_read_ms = 5;
    s_allocs = 0;
    for (int i = 0; i < 8; i++) {
        o[i] = (opener_t){ .app = i + 1, .path = good };
        pthread_create(&t[i], NULL, opener, &o[i]);
    }
    for (int i = 0; i < 8; i++) pthread_join(t[i], NULL);
    CHECK(s_allocs == 1 && s_live == 1);
    for (int i = 0; i < 8; i++) {
        CHECK(o[i].status == NLIB_OK && o[i].code == o[0].code);
        fmrb_nlib_app_ended(i + 1);
    }
    CHECK(s_live == 0);
    // All wait for a load that fails, and then try it themselves
    for (int i = 0; i < 4; i++) {
        o[i] = (opener_t){ .app = i + 1, .path = broken };
        pthread_create(&t[i], NULL, opener, &o[i]);
    }
    for (int i = 0; i < 4; i++) pthread_join(t[i], NULL);
    for (int i = 0; i < 4; i++) CHECK(o[i].status == NLIB_HASH);
    CHECK(s_live == 0);
    g_read_ms = 0;
}

// The loader's task is killed while it reads; the one that waits takes over
static void test_killed_load(const char *good)
{
    pthread_t t[2];
    opener_t o[2] = { { .app = 1, .path = good, .killed_at = 2 }, { .app = 2, .path = good } };
    s_allocs = 0;
    pthread_create(&t[0], NULL, opener, &o[0]);
    fmrb_task_delay(50);                // its head is read, its image is not
    CHECK(s_allocs == 1);
    pthread_create(&t[1], NULL, opener, &o[1]);
    fmrb_task_delay(50);
    CHECK(s_allocs == 1 && !o[1].code);
    fmrb_nlib_app_ended(1);
    pthread_join(t[1], NULL);
    CHECK(o[1].status == NLIB_OK && s_allocs == 2 && s_live == 1);
    fmrb_nlib_app_ended(2);
    CHECK(s_live == 0);

    // An app that is told to end while it waits for another's load
    o[0] = (opener_t){ .app = 3, .path = good, .killed_at = 2 };
    o[1] = (opener_t){ .app = 4, .path = good };
    pthread_create(&t[0], NULL, opener, &o[0]);
    fmrb_task_delay(50);
    pthread_create(&t[1], NULL, opener, &o[1]);
    fmrb_task_delay(20);
    s_stop = true;
    pthread_join(t[1], NULL);
    s_stop = false;
    CHECK(o[1].status == NLIB_STOPPED);
    fmrb_nlib_app_ended(3);
    fmrb_nlib_app_ended(4);
    CHECK(s_live == 0);
}

static void test_broken(const uint8_t *good, size_t n)
{
    uint8_t *p = malloc(n);
    for (size_t i = 0; i < n; i++) {
        memcpy(p, good, n);
        p[i] ^= (uint8_t)(1u << (i % 8));
        CHECK(try_bytes(p, n) != NLIB_OK);
    }
    for (size_t cut = 0; cut < n; cut++) CHECK(try_bytes(good, cut) != NLIB_OK);
    uint8_t *longer = calloc(1, n + 4);
    memcpy(longer, good, n);
    CHECK(try_bytes(longer, n + 4) == NLIB_SHORT);
    free(longer);

    // The right hash, but values that cannot be. Not one may be read or
    // written outside; a few of them make a file that is right.
    static const uint32_t odd[] = { 0, 1, 2, 3, 4, 7, 8, 47, 48, 4095, 4096, 0x7fffffff, 0x80000000, 0xfffffff8, 0xfffffffc, 0xffffffff };
    for (size_t field = 4; field < offsetof(nlib_head_t, hash); field += 4) {
        for (size_t i = 0; i < sizeof(odd) / sizeof(odd[0]); i++) {
            memcpy(p, good, n);
            memcpy(p + field, &odd[i], 4);
            (void)try_signed(p, n);
            uint32_t v;
            memcpy(&v, good + field, 4);
            for (int d = -8; d <= 8; d += 4) {
                const uint32_t near = v + (uint32_t)d;
                memcpy(p, good, n);
                memcpy(p + field, &near, 4);
                (void)try_signed(p, n);
            }
        }
    }
    memcpy(p, good, n);
    CHECK(try_signed(p, n) == NLIB_OK);
    nlib_head_t h;
    memcpy(&h, good, sizeof(h));
    // Addresses and the list of functions, changed at random
    srand(1);
    const size_t list = sizeof(h) + h.image_size;
    for (int i = 0; i < 4000; i++) {
        memcpy(p, good, n);
        const uint32_t v = i % 3 == 0 ? (uint32_t)rand() * 2u : i % 3 == 1 ? (uint32_t)rand() % (h.image_size + 16) : odd[(size_t)rand() % 16];
        if (i & 1) memcpy(p + list + 4 * ((size_t)rand() % h.relocs), &v, 4);
        else memcpy(p + sizeof(h) + h.funcs + 4 * ((size_t)rand() % (h.nfuncs * sizeof(fmrb_nlib_func_t) / 4)), &v, 4);
        (void)try_signed(p, n);
    }
    // The table's version and the CPU
    memcpy(p, good, n);
    p[4]++;
    CHECK(try_signed(p, n) == NLIB_API);
    memcpy(p, good, n);
    p[6] = NLIB_CPU_ESP32P4;
    CHECK(try_signed(p, n) == NLIB_CPU);
    free(p);
}

static void test_types(void)
{
    char a[FMRB_NLIB_ARGS + 1];
    uint8_t k[FMRB_NLIB_ARGS + 1];
    CHECK(nlib_types(">v", a, k) == 0 && a[0] == 'v');
    CHECK(nlib_types("ifsSh3x9>h2", a, k) == 6 && k[4] == 3 && k[5] == 9 && a[6] == 'h' && k[6] == 2);
    CHECK(nlib_types("iiiiiiii>i", a, k) == 8);
    static const char *const bad[] = { "", "i", ">", "iiiiiiiii>i", ">x0", ">S", "v>v", "h>v", ">h", ">hh", ">ii", "i>i>", "i >i" };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) CHECK(nlib_types(bad[i], a, k) == -1);
}

int main(int argc, char **argv)
{
    (void)argc;
    s_dir = argv[1];
    const char *path = argv[2];
    FILE *f = fopen(path, "rb");
    static uint8_t good[65536];
    const size_t n = fread(good, 1, sizeof(good), f);
    fclose(f);
    char broken[512];
    snprintf(broken, sizeof(broken), "%s/broken.fnl", s_dir);
    good[200] ^= 1;
    f = fopen(broken, "wb");
    fwrite(good, 1, n, f);
    fclose(f);
    good[200] ^= 1;

    test_types();
    test_calls(path);
    test_users(path);
    test_at_once(path, broken);
    test_killed_load(path);
    test_broken(good, n);
    if (s_failed) return 1;
    printf("native_lib: the loader of .fnl files is ok (%zu bytes, each changed and cut)\n", n);
    return 0;
}
