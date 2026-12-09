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
// Here the fill is done once at boot, and the critical sections only move
// the stack bounds. While on the shared stack the task's bounds span from
// the bottom of the shared stack to the top of its own (PSRAM is below
// internal RAM on the P4), so an interrupt at any point of the switch finds
// the stack pointer inside them.
//
// RISC-V (the P4) and Xtensa (the S3) each have their own switch below.
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include "fmrb_log.h"
#include "fmrb_mem.h"

void fmrb_compile_stack_init(void);
void mrc_run_on_compile_stack(void (*fn)(void *), void *arg);

#if defined(__riscv)

// From esp_system's private hw_stack_guard.h (not on main's include path).
void esp_hw_stack_guard_monitor_start(void);
void esp_hw_stack_guard_monitor_stop(void);
void esp_hw_stack_guard_set_bounds(uint32_t sp_min, uint32_t sp_max);

#define COMPILE_STACK_BYTES (32 * 1024)

static const char *TAG = "compile_stack";

static SemaphoreHandle_t s_owner; // one compile at a time on the shared stack
static uint8_t *s_stack;          // 16-byte aligned bottom
static uint8_t *s_top;            // 16-byte aligned top
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

// Move the task's bounds: FreeRTOS reloads the stack guard and the
// end-of-stack watchpoint from pxStack / pxEndOfStack at every switch-in,
// and this sets them for the running moment too.
static void set_task_bounds(StaticTask_t *tcb, void *lo, void *hi)
{
    portENTER_CRITICAL(&s_mux);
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
    portEXIT_CRITICAL(&s_mux);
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

// The ESP32-S3. The switch itself is IDF's esp_shared_stack_invoke_function
// (assembly: loads sp from xtensa_shared_stack, calls the callback with
// callx4, then longjmps back to xtensa_shared_stack_env), driven here the way
// esp_execute_shared_stack_function drives it, less the fill inside the
// critical section. Window overflows during the compile spill the caller's
// registers to the caller's own frames, which stay where they were. FreeRTOS
// on Xtensa checks only pxStack (the low end), which moves to the bottom of
// the shared stack for the compile; PSRAM is below internal RAM here too.
#include <setjmp.h>

extern StackType_t *xtensa_shared_stack;
extern void (*xtensa_shared_stack_callback)(void);
extern jmp_buf xtensa_shared_stack_env;
extern bool xtensa_shared_stack_function_done;
extern void esp_shared_stack_invoke_function(void);

#define COMPILE_STACK_BYTES (32 * 1024)

static const char *TAG = "compile_stack";

static SemaphoreHandle_t s_owner; // one compile at a time on the shared stack
static uint8_t *s_stack;          // 16-byte aligned bottom
static uint8_t *s_top;            // 16-byte aligned top
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static void (*s_fn)(void *);
static void *s_arg;

static void compile_stack_trampoline(void)
{
    s_fn(s_arg);
}

static void set_task_low_bound(StaticTask_t *tcb, void *lo)
{
    portENTER_CRITICAL(&s_mux);
    tcb->pxDummy6 = lo;
#if CONFIG_FREERTOS_WATCHPOINT_END_OF_STACK
    vPortSetStackWatchpoint(lo);
#endif
    portEXIT_CRITICAL(&s_mux);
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
        xtensa_shared_stack = (StackType_t *)(s_top - 16);
        xtensa_shared_stack_callback = compile_stack_trampoline;
        xtensa_shared_stack_function_done = false;
        set_task_low_bound(tcb, s_stack);
        setjmp(xtensa_shared_stack_env);
        if (!xtensa_shared_stack_function_done) {
            esp_shared_stack_invoke_function();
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
