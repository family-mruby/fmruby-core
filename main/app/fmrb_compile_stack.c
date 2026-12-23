// Ruby compiles on a stack of their own (the strong definition of
// mrc_run_on_compile_stack, whose weak default in the compiler just calls).
//
// Prism recurses once per nesting level of an expression, and a compile
// reached from running Ruby -- require, eval -- starts below the VM's own
// frames. On 3.5.0 (Prism 2) a 17 KB app with three requires overflowed its
// 16 KB task stack while compiling. Rather than every app task paying for
// the worst compile in internal RAM, the compiling task moves its stack
// pointer onto one shared stack in the system pool (PSRAM) for the length
// of the compile, and compiles run one at a time. The task stays the same
// task, which matters: the compiler finds the app's VM and heap through the
// current task. A compile does not touch flash itself (the caller has read
// the file already); while another task does, this one waits like any task
// with a PSRAM stack (wifi_mgr has one). PSRAM is a little slower than
// internal RAM, which compiles, being rare, can afford.
//
// Not esp_execute_shared_stack_function: it fills the whole stack with its
// pattern inside a critical section, and on the P4 a fill of PSRAM there
// meeting a flash access from the other core hung both cores until the
// hardware watchdog reset the board (seen at the third compile of a boot).
// Here the fill is done once at boot, and interrupts are held off only while
// the stack bounds move. While on the shared stack the task's bounds span from
// the bottom of the shared stack to the top of its own (PSRAM is below
// internal RAM on the P4), so an interrupt at any point of the switch finds
// the stack pointer inside them.
//
// RISC-V (the P4) and Xtensa (the S3) each have their own switch below.
//
// Two ways a compile can end early are taken care of here. An exception of the
// VM (NoMemoryError: the compiler allocates from the app's pool) is caught on
// the shared stack and raised again on the task's own, so the bounds and the
// lock go back. And a task that is deleted could not give the lock back, so
// fmrb_app_kill holds it across the delete (fmrb_compile_stack.h).
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include <mruby.h>
#include <mruby/throw.h>
#include "fmrb_log.h"
#include "fmrb_mem.h"
#include "fmrb_attr.h"
#include "fmrb_compile_stack.h"

void mrc_run_on_compile_stack(void (*fn)(void *), void *arg);
bool pm_stack_low(void);
bool pm_walk_stack_low(void);
void fmrb_prism_run(void (*fn)(void *), void *arg, size_t walk);
extern void *fmrb_current_compile_mrb(void); // fmrb_app.c

#if defined(__riscv) || defined(__XTENSA__)

// What a compile may use, and below it what is left when the compiler is told
// to stop (pm_stack_low). The reserve is on top of the 32 KB, so nothing that
// fits in them is refused. It has to hold what runs between two of the
// compiler's checks: at most 2.7 KB of the compiler's own frames (GCC's call
// graph, RISC-V and Xtensa), below them the C library (number conversion,
// printing the error) and an interrupt's registers. The 512 bytes are for the
// jump buffer of run_job.
#define COMPILE_STACK_USABLE (32 * 1024 + 512)
#define COMPILE_STACK_RESERVE (6 * 1024)
#define COMPILE_STACK_BYTES (COMPILE_STACK_USABLE + COMPILE_STACK_RESERVE)
// The same for a parse on a task's own stack (fmrb_prism_run)
#define OWN_STACK_RESERVE (4 * 1024)
#define MAX_WATCHES 8

static const char *TAG = "compile_stack";

// In PSRAM, like everything of this file: no internal RAM but the mutex's.
FMRB_EXT_RAM_BSS_ATTR static SemaphoreHandle_t s_owner; // one compile at a time on the shared stack
FMRB_EXT_RAM_BSS_ATTR static uint8_t *s_stack;          // 16-byte aligned bottom
FMRB_EXT_RAM_BSS_ATTR static uint8_t *s_top;            // 16-byte aligned top
FMRB_EXT_RAM_BSS_ATTR static size_t s_walk;             // of the job on it: see fmrb_prism_run

// Tasks that parse on their own stack now
typedef struct {
    TaskHandle_t task;          // NULL: free
    uintptr_t low, high;        // the stack below the call
    bool refused;               // pm_stack_low said so
} watch_t;
FMRB_EXT_RAM_BSS_ATTR static watch_t s_watch[MAX_WATCHES];

typedef struct {
    void (*fn)(void *);
    void *arg;
    mrb_state *mrb;             // the task's VM, when something would catch its exception
    bool raised;
} job_t;

static job_t make_job(void (*fn)(void *), void *arg)
{
    mrb_state *mrb = fmrb_current_compile_mrb();
    return (job_t){ .fn = fn, .arg = arg, .mrb = mrb && mrb->jmp ? mrb : NULL };
}

static void run_job(void *p)
{
    job_t *j = p;
    if (!j->mrb) {
        j->fn(j->arg);
        return;
    }
    struct mrb_jmpbuf *const prev = j->mrb->jmp;
    struct mrb_jmpbuf here;
    MRB_TRY(&here) {
        j->mrb->jmp = &here;
        j->fn(j->arg);
    } MRB_CATCH(&here) {
        j->raised = true;
    } MRB_END_EXC(&here);
    j->mrb->jmp = prev;
}

// mrb->exc is as the raise left it: go on to whoever would have caught it.
static void raise_again(const job_t *j)
{
    if (j->raised) {
        MRB_THROW(j->mrb->jmp);
    }
}

// Call fn(arg) with the task's stack moved to the shared one, and back
static void run_on_shared_stack(StaticTask_t *tcb, void (*fn)(void *), void *arg);

#if defined(__riscv)

// From esp_system's private hw_stack_guard.h (not on main's include path).
void esp_hw_stack_guard_monitor_start(void);
void esp_hw_stack_guard_monitor_stop(void);
void esp_hw_stack_guard_set_bounds(uint32_t sp_min, uint32_t sp_max);

// Move the task's bounds: FreeRTOS reloads the stack guard and the
// end-of-stack watchpoint from pxStack / pxEndOfStack at every switch-in,
// and this sets them for the running moment too.
static void set_task_bounds(StaticTask_t *tcb, void *lo, void *hi)
{
    // Only this core's interrupts matter (they are what could switch the
    // task out half-way); no spinlock, so nothing of this in internal RAM.
    UBaseType_t mask = portSET_INTERRUPT_MASK_FROM_ISR();
#if CONFIG_ESP_SYSTEM_HW_STACK_GUARD
    esp_hw_stack_guard_monitor_stop();
#endif
    tcb->pxDummy6 = lo;
    tcb->pxDummy8 = hi;
#if CONFIG_FREERTOS_WATCHPOINT_END_OF_STACK
    vPortSetStackWatchpoint(lo);
#endif
#if CONFIG_ESP_SYSTEM_HW_STACK_GUARD
    esp_hw_stack_guard_set_bounds((uint32_t)lo, (uint32_t)hi);
    esp_hw_stack_guard_monitor_start();
#endif
    portCLEAR_INTERRUPT_MASK_FROM_ISR(mask);
}

// Call fn(arg) with sp at top; the old sp is kept in the first slot below top.
static void __attribute__((noinline)) call_on_stack(uint8_t *top, void (*fn)(void *), void *arg)
{
    __asm__ volatile(
        "mv   t0, sp       \n"
        "addi sp, %0, -16  \n"
        "sw   t0, 0(sp)    \n"
        "mv   a0, %2       \n"
        "jalr ra, 0(%1)    \n"
        "lw   sp, 0(sp)    \n"
        :
        : "r"(top), "r"(fn), "r"(arg)
        : "ra", "t0", "t1", "t2", "t3", "t4", "t5", "t6",
          "a0", "a1", "a2", "a3", "a4", "a5", "a6", "a7",
#ifdef __riscv_flen
          "ft0", "ft1", "ft2", "ft3", "ft4", "ft5", "ft6", "ft7", "ft8", "ft9", "ft10", "ft11",
          "fa0", "fa1", "fa2", "fa3", "fa4", "fa5", "fa6", "fa7",
#endif
          "memory");
}

static void run_on_shared_stack(StaticTask_t *tcb, void (*fn)(void *), void *arg)
{
    void *lo = tcb->pxDummy6;
    void *hi = tcb->pxDummy8;
    set_task_bounds(tcb, s_stack, hi);
    call_on_stack(s_top, fn, arg);
    set_task_bounds(tcb, lo, hi);
}

#else // __XTENSA__

// The ESP32-S3. The switch is a copy of ESP-IDF's esp_shared_stack_invoke_function
// (components/esp_system/port/arch/xtensa/expression_with_stack_asm.S, Apache-2.0,
// Espressif): load sp from a variable, call the callback with callx4, then
// longjmp back to where the caller did setjmp. A copy, not IDF's, because IDF's
// reads its own variables, which would put about 80 B in internal RAM; these
// are in PSRAM. The window ABI is why it is assembly: no window rotation at
// the switch. Window overflows during the compile spill the caller's registers
// to the caller's own frames, which stay where they were. FreeRTOS on Xtensa
// checks only pxStack (the low end), which moves to the bottom of the shared
// stack for the compile; PSRAM is below internal RAM here too.
#include <setjmp.h>

FMRB_EXT_RAM_BSS_ATTR static void (*s_fn)(void *);
FMRB_EXT_RAM_BSS_ATTR static void *s_arg;
// Read by the assembly below.
FMRB_EXT_RAM_BSS_ATTR __attribute__((used)) void *fmrb_cs_xt_sp;
FMRB_EXT_RAM_BSS_ATTR __attribute__((used)) void (*fmrb_cs_xt_cb)(void);
FMRB_EXT_RAM_BSS_ATTR __attribute__((used)) jmp_buf fmrb_cs_xt_env;
FMRB_EXT_RAM_BSS_ATTR __attribute__((used)) volatile int fmrb_cs_xt_done;

void fmrb_cs_xt_invoke(void);
__asm__(
    "    .text\n"
    "    .literal_position\n"
    "    .global fmrb_cs_xt_invoke\n"
    "    .type   fmrb_cs_xt_invoke,@function\n"
    "    .align  4\n"
    "fmrb_cs_xt_invoke:\n"
    "    movi    a0, 0\n"               // no window rotation here (see IDF)
    "    movi    a6, fmrb_cs_xt_sp\n"
    "    l32i    sp, a6, 0\n"           // the shared stack
    "    movi    a12, fmrb_cs_xt_cb\n"
    "    l32i    a12, a12, 0\n"
    "    callx4  a12\n"                 // the compile
    "    movi    a6, fmrb_cs_xt_done\n"
    "    movi    a7, 1\n"
    "    s32i    a7, a6, 0\n"
    "    movi    a6, fmrb_cs_xt_env\n"
    "    movi    a7, 0\n"
    "    movi    a12, longjmp\n"
    "    callx4  a12\n"                 // back to the setjmp, on the task's stack
    "    ret\n");

static void compile_stack_trampoline(void)
{
    s_fn(s_arg);
}

static void set_task_low_bound(StaticTask_t *tcb, void *lo)
{
    // Only this core's interrupts matter; no spinlock in internal RAM.
    UBaseType_t mask = portSET_INTERRUPT_MASK_FROM_ISR();
    tcb->pxDummy6 = lo;
#if CONFIG_FREERTOS_WATCHPOINT_END_OF_STACK
    vPortSetStackWatchpoint(lo);
#endif
    portCLEAR_INTERRUPT_MASK_FROM_ISR(mask);
}

static void run_on_shared_stack(StaticTask_t *task, void (*fn)(void *), void *arg)
{
    // volatile: read again after the longjmp back
    StaticTask_t *volatile tcb = task;
    void *volatile lo = tcb->pxDummy6;
    s_fn = fn;
    s_arg = arg;
    fmrb_cs_xt_sp = s_top - 16;
    fmrb_cs_xt_cb = compile_stack_trampoline;
    fmrb_cs_xt_done = 0;
    set_task_low_bound(tcb, s_stack);
    setjmp(fmrb_cs_xt_env);
    if (!fmrb_cs_xt_done) {
        fmrb_cs_xt_invoke();
    }
    set_task_low_bound(tcb, lo);
    s_fn = NULL;
    s_arg = NULL;
}

#endif

void fmrb_compile_stack_init(void)
{
    s_owner = xSemaphoreCreateMutex();
    uint8_t *raw = fmrb_sys_malloc(COMPILE_STACK_BYTES + 16);
    if (raw) {
        s_stack = (uint8_t *)(((uintptr_t)raw + 15) & ~(uintptr_t)15);
        s_top = s_stack + COMPILE_STACK_BYTES;
        memset(s_stack, 0xa5, COMPILE_STACK_BYTES); // FreeRTOS's fill, for the high-water mark
    }
    if (s_owner && s_stack) {
        FMRB_LOGI(TAG, "compiles run on a %d KB stack at %p", COMPILE_STACK_BYTES / 1024, (void *)s_stack);
    } else {
        FMRB_LOGW(TAG, "no compile stack: compiles run on the caller's stack");
    }
}

static bool on_shared_stack(uintptr_t sp)
{
    return s_stack && sp - (uintptr_t)s_stack < COMPILE_STACK_BYTES;
}

// Not without the stack, not when on it already, and not from a task whose
// stack lies below it (PSRAM; the bounds could not span both).
static bool can_switch(void)
{
    StaticTask_t *tcb = (StaticTask_t *)xTaskGetCurrentTaskHandle();
    return s_owner && s_stack && !on_shared_stack((uintptr_t)__builtin_frame_address(0)) &&
           (uintptr_t)s_top <= (uintptr_t)tcb->pxDummy6;
}

static void run_shared(void (*fn)(void *), void *arg, size_t walk)
{
    if (!can_switch()) {
        fn(arg);
        return;
    }
    StaticTask_t *tcb = (StaticTask_t *)xTaskGetCurrentTaskHandle();
    job_t j = make_job(fn, arg);
    xSemaphoreTake(s_owner, portMAX_DELAY);
    s_walk = walk;
    run_on_shared_stack(tcb, run_job, &j);
    s_walk = 0;
    xSemaphoreGive(s_owner);
    raise_again(&j);
}

void mrc_run_on_compile_stack(void (*fn)(void *), void *arg)
{
    run_shared(fn, arg, 0);
}

// ---- a kill ----------------------------------------------------------------

bool fmrb_compile_stack_used_by(void *task)
{
    return s_owner && xSemaphoreGetMutexHolder(s_owner) == (TaskHandle_t)task;
}

bool fmrb_compile_stack_hold(uint32_t ms)
{
    return !s_owner || xSemaphoreTake(s_owner, pdMS_TO_TICKS(ms)) == pdTRUE;
}

void fmrb_compile_stack_release(void *deleted)
{
    for (int i = 0; deleted && i < MAX_WATCHES; i++) {
        if (s_watch[i].task == (TaskHandle_t)deleted) s_watch[i].task = NULL;
    }
    if (s_owner) xSemaphoreGive(s_owner);
}

// ---- source nested too deeply ----------------------------------------------

static bool low(uintptr_t sp, size_t reserve)
{
    if (on_shared_stack(sp)) {
        return sp - (uintptr_t)s_stack < reserve;
    }
    for (int i = 0; i < MAX_WATCHES; i++) {
        watch_t *w = &s_watch[i];
        if (w->task && sp >= w->low && sp < w->high) {
            if (sp - w->low >= OWN_STACK_RESERVE) return false;
            w->refused = true;
            return true;
        }
    }
    return false; // a parse nobody watches is not judged
}

// The strong definitions of prism's weak functions (lib/upstream/patch/
// compiler/prism-stack-check.patch). The first is asked at every nesting level
// of a compile: true ends it with a syntax error ("nesting too deep") where it
// would otherwise run off the stack and reset the board. The second is asked
// at every node of a walk over the tree: true leaves out what is below it.
bool pm_stack_low(void)
{
    return low((uintptr_t)__builtin_frame_address(0), COMPILE_STACK_RESERVE);
}

bool pm_walk_stack_low(void)
{
    return low((uintptr_t)__builtin_frame_address(0),
               s_walk > COMPILE_STACK_RESERVE ? s_walk : COMPILE_STACK_RESERVE);
}

static watch_t *watch_this_stack(void)
{
    const TaskHandle_t me = xTaskGetCurrentTaskHandle();
    watch_t *w = NULL;
    for (int i = 0; i < MAX_WATCHES && !w; i++) {
        TaskHandle_t none = NULL;
        // Taken with one atomic store: two editors may be here at once
        if (__atomic_compare_exchange_n(&s_watch[i].task, &none, me, false, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
            w = &s_watch[i];
        }
    }
    if (w) {
        w->low = (uintptr_t)pxTaskGetStackStart(NULL);
        w->high = (uintptr_t)__builtin_frame_address(0);
        w->refused = false;
    }
    return w;
}

// For prism outside a compile (the strong definition of the weak one in
// picoruby-syntax-highlight). fn can be called twice: on the task's own stack
// first, which waits for nobody -- the editor colours the line being typed --
// and once more on the shared one if the source turned out too deep for it.
// walk: what fn's walk over the tree needs below a node of it; a walk that
// needs any goes to the shared stack at once.
void fmrb_prism_run(void (*fn)(void *), void *arg, size_t walk)
{
    watch_t *w = walk || on_shared_stack((uintptr_t)__builtin_frame_address(0)) ? NULL : watch_this_stack();
    if (w) {
        job_t j = make_job(fn, arg);
        run_job(&j);
        const bool refused = w->refused;
        __atomic_store_n(&w->task, NULL, __ATOMIC_RELEASE);
        raise_again(&j);
        if (!refused || !can_switch()) return;
    }
    run_shared(fn, arg, walk);
}

#else

void fmrb_compile_stack_init(void) {}
bool fmrb_compile_stack_used_by(void *task) { (void)task; return false; }
bool fmrb_compile_stack_hold(uint32_t ms) { (void)ms; return true; }
void fmrb_compile_stack_release(void *deleted) { (void)deleted; }

void mrc_run_on_compile_stack(void (*fn)(void *), void *arg)
{
    fn(arg);
}

#endif
