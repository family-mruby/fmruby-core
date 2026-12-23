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
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include "fmrb_log.h"
#include "fmrb_mem.h"
#include "fmrb_attr.h"

void fmrb_compile_stack_init(void);
void mrc_run_on_compile_stack(void (*fn)(void *), void *arg);
bool pm_stack_low(void);

// What a compile may use, and below it what is left when the compiler is told
// to stop (pm_stack_low at the end of this file). The reserve is on top of the
// 32 KB, so nothing that fits in them is refused. It has to hold what runs
// between two of the compiler's checks: at most 2.3 KB of the compiler's own
// frames (GCC's call graph, RISC-V and Xtensa), below them the C library
// (number conversion, printing the error) and an interrupt's registers.
#define COMPILE_STACK_USABLE (32 * 1024)
#define COMPILE_STACK_RESERVE (6 * 1024)
#define COMPILE_STACK_BYTES (COMPILE_STACK_USABLE + COMPILE_STACK_RESERVE)

#if defined(__riscv)

// From esp_system's private hw_stack_guard.h (not on main's include path).
void esp_hw_stack_guard_monitor_start(void);
void esp_hw_stack_guard_monitor_stop(void);
void esp_hw_stack_guard_set_bounds(uint32_t sp_min, uint32_t sp_max);

static const char *TAG = "compile_stack";

// In PSRAM, like everything of this file: no internal RAM but the mutex's.
FMRB_EXT_RAM_BSS_ATTR static SemaphoreHandle_t s_owner; // one compile at a time on the shared stack
FMRB_EXT_RAM_BSS_ATTR static uint8_t *s_stack;          // 16-byte aligned bottom
FMRB_EXT_RAM_BSS_ATTR static uint8_t *s_top;            // 16-byte aligned top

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

void mrc_run_on_compile_stack(void (*fn)(void *), void *arg)
{
    // Without the stack, or already compiling on it: compile here.
    if (!s_owner || !s_stack || xSemaphoreGetMutexHolder(s_owner) == xTaskGetCurrentTaskHandle()) {
        fn(arg);
        return;
    }
    xSemaphoreTake(s_owner, portMAX_DELAY);
    StaticTask_t *tcb = (StaticTask_t *)xTaskGetCurrentTaskHandle();
    void *lo = tcb->pxDummy6;
    void *hi = tcb->pxDummy8;
    if ((uintptr_t)s_top <= (uintptr_t)lo) {
        // Shared stack below the task's own: bounds that span both.
        set_task_bounds(tcb, s_stack, hi);
        call_on_stack(s_top, fn, arg);
        set_task_bounds(tcb, lo, hi);
    } else {
        fn(arg); // a task whose stack lies below the shared one (not on the P4)
    }
    xSemaphoreGive(s_owner);
}

#elif defined(__XTENSA__)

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

static const char *TAG = "compile_stack";

// In PSRAM, like everything of this file: no internal RAM but the mutex's.
FMRB_EXT_RAM_BSS_ATTR static SemaphoreHandle_t s_owner; // one compile at a time on the shared stack
FMRB_EXT_RAM_BSS_ATTR static uint8_t *s_stack;          // 16-byte aligned bottom
FMRB_EXT_RAM_BSS_ATTR static uint8_t *s_top;            // 16-byte aligned top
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

void mrc_run_on_compile_stack(void (*fn)(void *), void *arg)
{
    // Without the stack, or already compiling on it: compile here.
    if (!s_owner || !s_stack || xSemaphoreGetMutexHolder(s_owner) == xTaskGetCurrentTaskHandle()) {
        fn(arg);
        return;
    }
    xSemaphoreTake(s_owner, portMAX_DELAY);
    // volatile: read again after the longjmp back
    StaticTask_t *volatile tcb = (StaticTask_t *)xTaskGetCurrentTaskHandle();
    void *volatile lo = tcb->pxDummy6;
    if ((uintptr_t)s_top <= (uintptr_t)lo) {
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
    } else {
        fn(arg); // a task whose stack lies below the shared one
    }
    xSemaphoreGive(s_owner);
}

#else

void fmrb_compile_stack_init(void) {}

void mrc_run_on_compile_stack(void (*fn)(void *), void *arg)
{
    fn(arg);
}

#endif

#if defined(__riscv) || defined(__XTENSA__)

// The strong definition of prism's weak function (lib/upstream/patch/compiler/
// prism-stack-check.patch): asked at every nesting level of a compile. True
// ends the compile with a syntax error ("nesting too deep") where it would
// otherwise run off the stack and reset the board. Only on the shared stack:
// prism on a task's own stack (the editor's highlighting) is not judged.
bool pm_stack_low(void)
{
    uintptr_t sp = (uintptr_t)__builtin_frame_address(0);
    return s_stack && sp - (uintptr_t)s_stack < COMPILE_STACK_RESERVE;
}

#endif
