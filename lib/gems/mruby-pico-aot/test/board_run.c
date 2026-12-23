/*
 * What test/driver.c needs to run the machine code of paotc --rv32 and
 * --xtensa under qemu-riscv32 and qemu-xtensa: the system calls of Linux for the toolchain's newlib, the
 * loader, and a call that looks whether the method keeps what a C function
 * must keep.
 */
#include <errno.h>
#include <fcntl.h>
#include <reent.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/lock.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include "paot_rt.h"

/* the numbers the backends and paot_image.c are written with */
#define AT(type, member, n) _Static_assert(offsetof(type, member) == (n), #type)
AT(paot_ctx, stop, 0); AT(paot_ctx, iv, 4); AT(paot_ctx, ret, 8); AT(paot_ctx, value, 16);
AT(paot_ctx, fns, 24); AT(paot_fns, div64, 0); AT(paot_fns, mod64, 4); AT(paot_fns, fmod32, 8); AT(paot_fns, i64_to_f32, 12);
AT(paot_fns, f32_to_i64, 16); AT(paot_fns, f64_to_f32, 20); AT(paot_fns, f32_to_f64, 24);
#ifdef __XTENSA__
AT(paot_fns, div32f, 28); AT(paot_fns, sqrt32, 32); AT(paot_fns, mult64, 36); AT(paot_fns, shift_left, 40); AT(paot_fns, shift_right, 44);
#endif
AT(paot_val, v, 0); AT(paot_val, tt, 8); _Static_assert(sizeof(paot_val) == 16, "paot_val");
AT(paot_buf, p, 0); AT(paot_buf, len, 4); _Static_assert(sizeof(paot_slot) == 8, "paot_slot");
AT(paot_var, name, 0); AT(paot_var, type, 4); AT(paot_var, use, 5); _Static_assert(sizeof(paot_var) == 8, "paot_var");
AT(paot_method_desc, entry, 4); AT(paot_method_desc, params, 8); AT(paot_method_desc, ivar_use, 12);
AT(paot_method_desc, nparams, 16); AT(paot_method_desc, ret, 17); _Static_assert(sizeof(paot_method_desc) == 20, "method");
AT(paot_class_desc, ivars, 4); AT(paot_class_desc, methods, 8); AT(paot_class_desc, nivars, 12);
AT(paot_class_desc, nmethods, 16); _Static_assert(sizeof(paot_class_desc) == 20, "class");
AT(paot_site, name, 4); AT(paot_site, line, 8); AT(paot_site, err, 12); AT(paot_site, type, 13); AT(paot_site, where, 14);
_Static_assert(sizeof(paot_site) == 16, "site");
AT(paot_unit_desc, sites, 4); AT(paot_unit_desc, nclasses, 8); AT(paot_unit_desc, nsites, 12);

#ifdef __riscv
enum { SYS_OPENAT = 56, SYS_CLOSE = 57, SYS_READ = 63, SYS_WRITE = 64, SYS_EXIT = 94, SYS_SETITIMER = 103, SYS_SIGACTION = 134, SYS_MMAP = 222 };
static long sys(long n, long a, long b, long c, long d, long e, long f)
{
    register long a7 __asm__("a7") = n, a0 __asm__("a0") = a, a1 __asm__("a1") = b, a2 __asm__("a2") = c;
    register long a3 __asm__("a3") = d, a4 __asm__("a4") = e, a5 __asm__("a5") = f;
    __asm__ volatile("ecall" : "+r"(a0) : "r"(a7), "r"(a1), "r"(a2), "r"(a3), "r"(a4), "r"(a5) : "memory");
    return a0;
}
#else
/* no operating system: the simulator's own calls (test/board_xtensa.S has the start) */
enum { SYS_EXIT = 1, SYS_READ = 3, SYS_WRITE = 4, SYS_OPEN = 5, SYS_CLOSE = 6, SYS_ARGC = 1000, SYS_ARGV = 1002 };
static long sys(long n, long a, long b, long c, long d, long e, long f)
{
    register long a2 __asm__("a2") = n, a3 __asm__("a3") = a, a4 __asm__("a4") = b, a5 __asm__("a5") = c;
    (void)d;
    (void)e;
    (void)f;
    __asm__ volatile("simcall" : "+r"(a2), "+r"(a3) : "r"(a4), "r"(a5) : "memory");
    return a2;
}
#endif

/* ---- newlib's lower half ------------------------------------------------- */

static struct _reent reent = _REENT_INIT(reent);
struct _reent *__getreent(void) { return &reent; }
ssize_t _write_r(struct _reent *r, int fd, const void *p, size_t n) { (void)r; return sys(SYS_WRITE, fd, (long)p, (long)n, 0, 0, 0); }
ssize_t _read_r(struct _reent *r, int fd, void *p, size_t n) { (void)r; return sys(SYS_READ, fd, (long)p, (long)n, 0, 0, 0); }
int _open_r(struct _reent *r, const char *p, int flags, int mode)
{
    (void)r;
    (void)flags;
#ifdef __riscv
    return (int)sys(SYS_OPENAT, -100, (long)p, 0, mode, 0, 0);
#else
    return (int)sys(SYS_OPEN, (long)p, 0, mode, 0, 0, 0);
#endif
}
int _close_r(struct _reent *r, int fd) { (void)r; return (int)sys(SYS_CLOSE, fd, 0, 0, 0, 0, 0); }
off_t _lseek_r(struct _reent *r, int fd, off_t at, int how) { (void)r; (void)fd; (void)at; (void)how; return -1; }
int _fstat_r(struct _reent *r, int fd, struct stat *s) { (void)r; memset(s, 0, sizeof *s); s->st_mode = fd < 3 ? S_IFCHR : S_IFREG; return 0; }
int _isatty_r(struct _reent *r, int fd) { (void)r; (void)fd; return 0; }
int _kill_r(struct _reent *r, int p, int s) { (void)r; (void)p; (void)s; return -1; }
int _getpid_r(struct _reent *r) { (void)r; return 1; }
void _exit(int s) { for (;;) sys(SYS_EXIT, s, 0, 0, 0, 0, 0); }
void *_sbrk_r(struct _reent *r, ptrdiff_t n)
{
    static char heap[24 << 20] __attribute__((aligned(16)));
    static size_t used;
    (void)r;
    if (used + (size_t)n > sizeof heap) return (void *)-1;
    used += (size_t)n;
    return heap + used - n;
}
/* one thread: nothing to lock */
#define LOCK(name, type) void __retarget_lock_##name(type l) { (void)l; }
#define TRY(name) int __retarget_lock_##name(_LOCK_T l) { (void)l; return 1; }
struct __lock { int none; };
struct __lock __lock___sinit_recursive_mutex, __lock___malloc_recursive_mutex, __lock___env_recursive_mutex,
    __lock___sfp_recursive_mutex, __lock___atexit_recursive_mutex, __lock___at_quick_exit_mutex, __lock___tz_mutex,
    __lock___dd_hash_mutex, __lock___arc4random_mutex;
LOCK(init, _LOCK_T *)
LOCK(init_recursive, _LOCK_T *)
LOCK(close, _LOCK_T)
LOCK(close_recursive, _LOCK_T)
LOCK(acquire, _LOCK_T)
LOCK(acquire_recursive, _LOCK_T)
LOCK(release, _LOCK_T)
LOCK(release_recursive, _LOCK_T)
TRY(try_acquire)
TRY(try_acquire_recursive)

#ifdef __riscv
/* SIGALRM after so many milliseconds, as driver.c asks for */
_sig_func_ptr signal(int s, _sig_func_ptr f)
{
    struct { _sig_func_ptr f; unsigned long flags; unsigned long mask[2]; } a = { f, 0, { 0, 0 } };
    (void)s;
    sys(SYS_SIGACTION, 14, (long)&a, 0, 8, 0, 0);
    return f;
}
int setitimer(int which, const struct itimerval *v, struct itimerval *old)
{
    long t[4] = { 0, 0, (long)v->it_value.tv_sec, (long)v->it_value.tv_usec };
    (void)old;
    return (int)sys(SYS_SETITIMER, which, (long)t, 0, 0, 0, 0);
}
#else
struct { volatile uint8_t up; uint32_t kept; } paot_stop;
_sig_func_ptr signal(int s, _sig_func_ptr f) { (void)s; return f; }
int setitimer(int which, const struct itimerval *v, struct itimerval *old)
{
    uint32_t t;
    (void)which;
    (void)old;
    __asm__ volatile("rsr.ccount %0\nadd %0, %0, %1\nwsr.ccompare0 %0\nmovi %0, 64\nwsr.intenable %0\nrsync"        /* number 6 */
                     : "=&r"(t) : "r"((uint32_t)v->it_value.tv_usec * 10));
    return 0;
}
#endif

int main(int argc, char **argv);
#ifdef __riscv
__attribute__((used)) static void begin(long *sp) { exit(main((int)sp[0], (char **)(sp + 1))); }
__asm__(".globl _start\n_start:\n.option push\n.option norelax\nla gp, __global_pointer$\n.option pop\nmv a0, sp\nandi sp, sp, -16\nj begin\n");
#else
__attribute__((used)) void begin(void)
{
    static uint32_t argv[1024];
    int n = (int)sys(SYS_ARGC, 0, 0, 0, 0, 0, 0);
    sys(SYS_ARGV, (long)argv, 0, 0, 0, 0, 0);
    exit(main(n, (char **)argv));
}
#endif

/* ---- the machine code ---------------------------------------------------- */

/* The file of paotc --rv32 or --xtensa: three numbers, the relocations, the
 * image. On the ESP32-S3 code runs at another address than it is written and
 * read at. Here, too: the code is in one copy of the image, all else in
 * another, and what is in the wrong one is overwritten. */
const paot_unit_desc *paot_image(const char *path)
{
    static uint8_t file[8 << 20];
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    size_t size = fread(file, 1, sizeof file, f);
    fclose(f);
    const uint32_t *h = (const uint32_t *)(void *)file;
    if (size < 12 || size != 12 + 4 * h[0] + h[1]) return NULL;
    const uint8_t *image = (const uint8_t *)(h + 3 + h[0]);
#ifdef __riscv
    /* readable, writable, executable; private and anonymous */
    long at = sys(SYS_MMAP, 0, (long)h[1], 7, 0x22, -1, 0);
    if (at < 0 && at > -4096) return NULL;
    uint8_t *code = (uint8_t *)at, *runs = code;
    uint32_t text = 0;
#else
    /* the bus of instructions: test/board_xtensa.ld leaves the rest of it free */
    static uint8_t copy[4 << 20] __attribute__((aligned(4096)));
    if (h[1] > sizeof copy) return NULL;
    uint8_t *code = copy, *runs = (uint8_t *)0x42000000;
    uint32_t text = *(const uint32_t *)(const void *)image;
#endif
    memcpy(code, image, h[1]);
    for (uint32_t i = 0; i < h[0]; i++) {
        uint32_t *p = (uint32_t *)(void *)(code + h[3 + i]);
        *p += (uint32_t)(*p < text ? runs : code);
    }
    if (text) {
        memcpy(runs, code, text);
        memset(runs + text, 0, h[1] - text);
        memset(code, 0, text);
    }
#ifdef __riscv
    __asm__ volatile("fence.i");
#else
    __asm__ volatile("isync");
#endif
    return (const paot_unit_desc *)(void *)(code + h[2]);
}

int32_t paot_enter_kept(paot_entry f, paot_ctx *c, const paot_slot *args, uint32_t *after);
#ifdef __riscv
/* s0..s11 and the bits of fs0..fs11 are 0x5a000000 + n during the call;
 * after[] gets them and how far sp is off */
__asm__(
    ".globl paot_enter_kept\npaot_enter_kept:\n"
    "addi sp, sp, -128\nsw ra, 0(sp)\nsw a3, 4(sp)\n"
    "sw s0, 8(sp)\nsw s1, 12(sp)\nsw s2, 16(sp)\nsw s3, 20(sp)\nsw s4, 24(sp)\nsw s5, 28(sp)\n"
    "sw s6, 32(sp)\nsw s7, 36(sp)\nsw s8, 40(sp)\nsw s9, 44(sp)\nsw s10, 48(sp)\nsw s11, 52(sp)\n"
    "fsw fs0, 64(sp)\nfsw fs1, 68(sp)\nfsw fs2, 72(sp)\nfsw fs3, 76(sp)\nfsw fs4, 80(sp)\nfsw fs5, 84(sp)\nfsw fs6, 88(sp)\nfsw fs7, 92(sp)\nfsw fs8, 96(sp)\nfsw fs9, 100(sp)\nfsw fs10, 104(sp)\nfsw fs11, 108(sp)\n"
    "mv t0, a0\nmv a0, a1\nmv a1, a2\n"
    "li s0, 0x5a000000\nli s1, 0x5a000001\nli s2, 0x5a000002\nli s3, 0x5a000003\nli s4, 0x5a000004\nli s5, 0x5a000005\n"
    "li s6, 0x5a000006\nli s7, 0x5a000007\nli s8, 0x5a000008\nli s9, 0x5a000009\nli s10, 0x5a00000a\nli s11, 0x5a00000b\n"
    "fmv.w.x fs0, s0\nfmv.w.x fs1, s1\nfmv.w.x fs2, s2\nfmv.w.x fs3, s3\nfmv.w.x fs4, s4\nfmv.w.x fs5, s5\nfmv.w.x fs6, s6\nfmv.w.x fs7, s7\nfmv.w.x fs8, s8\nfmv.w.x fs9, s9\nfmv.w.x fs10, s10\nfmv.w.x fs11, s11\n"
    "sw sp, 56(sp)\n"
    /* what is not promised at entry is not 0 either */
    "li a2, -1\nli a3, -1\nli a4, -1\nli a5, -1\nli a6, -1\nli a7, -1\nli t1, -1\nli t2, -1\nli t3, -1\nli t4, -1\nli t5, -1\nli t6, -1\n"
    "fmv.w.x ft0, t1\nfmv.w.x ft1, t1\nfmv.w.x ft2, t1\nfmv.w.x ft3, t1\nfmv.w.x ft4, t1\nfmv.w.x ft5, t1\nfmv.w.x ft6, t1\nfmv.w.x ft7, t1\nfmv.w.x ft8, t1\nfmv.w.x ft9, t1\nfmv.w.x ft10, t1\nfmv.w.x ft11, t1\nfmv.w.x fa0, t1\nfmv.w.x fa1, t1\nfmv.w.x fa2, t1\nfmv.w.x fa3, t1\nfmv.w.x fa4, t1\nfmv.w.x fa5, t1\nfmv.w.x fa6, t1\nfmv.w.x fa7, t1\n"
    "jalr t0\n"
    "lw t0, 4(sp)\n"
    "sw s0, 0(t0)\nsw s1, 4(t0)\nsw s2, 8(t0)\nsw s3, 12(t0)\nsw s4, 16(t0)\nsw s5, 20(t0)\n"
    "sw s6, 24(t0)\nsw s7, 28(t0)\nsw s8, 32(t0)\nsw s9, 36(t0)\nsw s10, 40(t0)\nsw s11, 44(t0)\n"
    "fsw fs0, 48(t0)\nfsw fs1, 52(t0)\nfsw fs2, 56(t0)\nfsw fs3, 60(t0)\nfsw fs4, 64(t0)\nfsw fs5, 68(t0)\nfsw fs6, 72(t0)\nfsw fs7, 76(t0)\nfsw fs8, 80(t0)\nfsw fs9, 84(t0)\nfsw fs10, 88(t0)\nfsw fs11, 92(t0)\n"
    "lw t1, 56(sp)\nsub t1, t1, sp\nsw t1, 96(t0)\n"
    "lw s0, 8(sp)\nlw s1, 12(sp)\nlw s2, 16(sp)\nlw s3, 20(sp)\nlw s4, 24(sp)\nlw s5, 28(sp)\n"
    "lw s6, 32(sp)\nlw s7, 36(sp)\nlw s8, 40(sp)\nlw s9, 44(sp)\nlw s10, 48(sp)\nlw s11, 52(sp)\n"
    "flw fs0, 64(sp)\nflw fs1, 68(sp)\nflw fs2, 72(sp)\nflw fs3, 76(sp)\nflw fs4, 80(sp)\nflw fs5, 84(sp)\nflw fs6, 88(sp)\nflw fs7, 92(sp)\nflw fs8, 96(sp)\nflw fs9, 100(sp)\nflw fs10, 104(sp)\nflw fs11, 108(sp)\n"
    "lw ra, 0(sp)\naddi sp, sp, 128\nret\n");

int32_t paot_enter(paot_entry f, paot_ctx *c, const paot_slot *args)
{
    uint32_t after[25];
    int32_t r = paot_enter_kept(f, c, args, after);
    for (uint32_t i = 0; i < 24; i++)
        if (after[i] != 0x5a000000u + i % 12) printf("(%ss%u is lost) ", i < 12 ? "" : "f", (unsigned)i % 12);
    if (after[24]) printf("(sp moved) ");
    return r;
}
#else
/* a2..a7 are 0x5a000002.. during the call. after[] gets them and how far a1 is
 * off. All else a method finds is not 0 either. The registers above belong to
 * the callee: how deep it goes, the windows are written to the stack */
__asm__(
    ".text\n.align 4\n.literal_position\n.globl paot_enter_kept\n.type paot_enter_kept, @function\npaot_enter_kept:\n"
    "entry a1, 80\ns32i a5, a1, 0\ns32i a1, a1, 4\nmov a8, a2\nmov a10, a3\nmov a11, a4\n"
    "movi a9, -1\nwfr f0, a9\nwfr f1, a9\nwfr f2, a9\nwfr f3, a9\nwfr f4, a9\nwfr f5, a9\nwfr f6, a9\nwfr f7, a9\n"
    "wfr f8, a9\nwfr f9, a9\nwfr f10, a9\nwfr f11, a9\nwfr f12, a9\nwfr f13, a9\nwfr f14, a9\nwfr f15, a9\n"
    "wsr.br a9\nmovi a12, -1\nmovi a13, -1\nmovi a14, -1\nmovi a15, -1\n"
    "movi a2, 0x5a000002\naddi a3, a2, 1\naddi a4, a2, 2\naddi a5, a2, 3\naddi a6, a2, 4\naddi a7, a2, 5\n"
    "callx8 a8\n"
    "l32i a8, a1, 0\ns32i a2, a8, 0\ns32i a3, a8, 4\ns32i a4, a8, 8\ns32i a5, a8, 12\ns32i a6, a8, 16\ns32i a7, a8, 20\n"
    "l32i a9, a1, 4\nsub a9, a9, a1\ns32i a9, a8, 24\nmov a2, a10\nretw\n");

int32_t paot_enter(paot_entry f, paot_ctx *c, const paot_slot *args)
{
    uint32_t after[7];
    int32_t r = paot_enter_kept(f, c, args, after);
    for (uint32_t i = 0; i < 6; i++)
        if (after[i] != 0x5a000002u + i) printf("(a%u is lost) ", (unsigned)i + 2);
    if (after[6]) printf("(a1 moved) ");
    return r;
}
#endif
