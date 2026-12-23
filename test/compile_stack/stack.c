// Runs main/app/fmrb_compile_stack.c as the P4's gcc makes it, under
// qemu-riscv32 (run.rb): the switch, an exception out of a compile, a kill,
// and a parse on the task's own stack.
#include "stub.h"
#include <setjmp.h>
#include <string.h>
#include <mruby/throw.h>
#include "fmrb_compile_stack.h"

void mrc_run_on_compile_stack(void (*fn)(void *), void *arg);
void fmrb_prism_run(void (*fn)(void *), void *arg, size_t walk);
bool pm_stack_low(void);
bool pm_walk_stack_low(void);

static long sys(long n, long a, long b, long c)
{
    register long a0 __asm__("a0") = a, a1 __asm__("a1") = b, a2 __asm__("a2") = c, a7 __asm__("a7") = n;
    __asm__ volatile("ecall" : "+r"(a0) : "r"(a1), "r"(a2), "r"(a7) : "memory");
    return a0;
}
static void say(const char *s) { sys(64, 1, (long)s, (long)strlen(s)); }
static void leave(int code) { sys(93, code, 0, 0); __builtin_unreachable(); }
static int bad;
static void check(bool ok, const char *what)
{
    if (!ok) bad = 1;
    say(ok ? "ok   " : "NG   ");
    say(what);
    say("\n");
}

// One task: the program itself, on the last OWN bytes below where it began.
// The pool lies below it, as PSRAM lies below internal RAM on the boards.
#define OWN (24 * 1024)
static uint8_t pool[64 * 1024] __attribute__((aligned(16)));
static StaticTask_t me, other;
static uintptr_t guard_lo, guard_hi, watchpoint;
static mrb_state vm;

TaskHandle_t xTaskGetCurrentTaskHandle(void) { return &me; }
uint8_t *pxTaskGetStackStart(TaskHandle_t t) { return (uint8_t *)(t ? t : &me)->pxDummy6; }
void vPortSetStackWatchpoint(void *p) { watchpoint = (uintptr_t)p; }
void esp_hw_stack_guard_monitor_start(void) {}
void esp_hw_stack_guard_monitor_stop(void) {}
void esp_hw_stack_guard_set_bounds(uint32_t lo, uint32_t hi) { guard_lo = lo; guard_hi = hi; }
void *fmrb_sys_malloc(size_t n) { return n <= sizeof(pool) ? pool : NULL; }
void *fmrb_current_compile_mrb(void) { return &vm; }

static __typeof__(*(SemaphoreHandle_t)0) mutex;
SemaphoreHandle_t xSemaphoreCreateMutex(void) { return &mutex; }
TaskHandle_t xSemaphoreGetMutexHolder(SemaphoreHandle_t m) { return m->holder; }
int xSemaphoreGive(SemaphoreHandle_t m) { m->holder = NULL; return pdTRUE; }
int xSemaphoreTake(SemaphoreHandle_t m, TickType_t ticks)
{
    if (m->holder) {
        if (ticks != portMAX_DELAY) return 0;
        say("NG   waits for the lock for good\n");
        leave(1);
    }
    m->holder = &me;
    return pdTRUE;
}

static bool in_pool(uintptr_t sp) { return sp - (uintptr_t)pool < sizeof(pool); }
static bool as_before(uintptr_t lo, uintptr_t hi)
{
    return me.pxDummy6 == (void *)lo && me.pxDummy8 == (void *)hi && guard_lo == lo && guard_hi == hi && watchpoint == lo;
}

static int calls, depth;
static bool shared, used_by_me;
static uintptr_t deepest;
static void compile(void *arg)
{
    (void)arg;
    calls++;
    shared = in_pool((uintptr_t)__builtin_frame_address(0)) && guard_lo == (uintptr_t)me.pxDummy6;
    used_by_me = fmrb_compile_stack_used_by(&me) && !fmrb_compile_stack_hold(10);
}
static void raise(void *arg)
{
    compile(arg);
    MRB_THROW(vm.jmp); // as mrb_malloc does without memory
}
static void __attribute__((noinline)) nest(int n)
{
    volatile char frame[500];
    frame[0] = (char)n;
    deepest = (uintptr_t)frame;
    if (n == 0 || pm_stack_low()) return;
    depth++;
    nest(n - 1);
    frame[1] = frame[0];
}
static void parse(void *arg)
{
    calls++;
    depth = 0;
    nest(*(int *)arg);
}
static void walk_low(void *arg) { *(bool *)arg = pm_walk_stack_low() && !pm_stack_low(); }

static void __attribute__((noinline)) body(void)
{
    const uintptr_t hi = (uintptr_t)__builtin_frame_address(0) + 256, lo = hi - OWN;
    me.pxDummy6 = (void *)lo;
    me.pxDummy8 = (void *)hi;
    fmrb_compile_stack_init();

    mrc_run_on_compile_stack(compile, NULL);
    check(calls == 1 && shared && used_by_me, "a compile runs on the shared stack, with the lock");
    check(as_before(lo, hi) && !mutex.holder, "after it: the bounds and the lock are back");

    struct mrb_jmpbuf outer;
    volatile bool caught = false;
    MRB_TRY(&outer) {
        vm.jmp = &outer;
        mrc_run_on_compile_stack(raise, NULL);
    } MRB_CATCH(&outer) {
        caught = true;
    } MRB_END_EXC(&outer);
    check(caught && vm.jmp == &outer, "an exception in a compile reaches the handler of the task");
    check(as_before(lo, hi), "after it: the bounds of the task are back");
    check(!mutex.holder, "after it: the lock is back");
    calls = 0;
    mrc_run_on_compile_stack(compile, NULL);
    check(calls == 1 && shared, "the next compile runs");
    vm.jmp = NULL;

    mutex.holder = &other;
    check(fmrb_compile_stack_used_by(&other) && !fmrb_compile_stack_hold(10), "a kill waits for the compile of the app");
    mutex.holder = NULL;
    check(fmrb_compile_stack_hold(10) && mutex.holder == &me, "a kill keeps compiles out");
    fmrb_compile_stack_release(&other);
    check(!mutex.holder, "and lets them in again");

    int n = 10;
    calls = 0;
    mutex.holder = &other;
    fmrb_prism_run(parse, &n, 0);
    check(calls == 1 && depth == 10 && !in_pool(deepest), "a small parse stays on the task's stack and waits for no lock");
    mutex.holder = NULL;
    n = 55;
    calls = 0;
    fmrb_prism_run(parse, &n, 0);
    check(calls == 2 && depth == 55 && in_pool(deepest), "one too deep for it is done again on the shared stack");
    n = 10000;
    fmrb_prism_run(parse, &n, 0);
    check(depth < 100 && deepest > (uintptr_t)pool + 4096, "one too deep for both stops above the end");
    check(as_before(lo, hi) && !mutex.holder, "after them: the bounds and the lock are back");
    bool low = false;
    fmrb_prism_run(walk_low, &low, 40 * 1024);
    check(low, "a walk is stopped by what it needs, a parse is not");
}

int main(void)
{
    body();
    leave(bad);
}

__attribute__((naked, used)) void _start(void)
{
    __asm__(".option push\n.option norelax\nla gp, __global_pointer$\n.option pop\nandi sp, sp, -16\ncall main\n");
}
