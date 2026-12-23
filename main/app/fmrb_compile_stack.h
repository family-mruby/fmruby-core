#pragma once

// The stack Ruby compiles on (fmrb_compile_stack.c, doc/reference/
// compile_stack.md): what the boot and a kill have to do with it.

#include <stdbool.h>
#include <stdint.h>
#include "sdkconfig.h"

#if !defined(CONFIG_IDF_TARGET_LINUX) && !defined(FMRB_PLATFORM_HOSTED)

void fmrb_compile_stack_init(void);

// Is this task on it now?
bool fmrb_compile_stack_used_by(void *task);

// Keep every task off it, so that one can be deleted: a task deleted on it
// would keep the lock for good, and with it every later compile. False when it
// is still in use after so long. Release also forgets the deleted task.
bool fmrb_compile_stack_hold(uint32_t ms);
void fmrb_compile_stack_release(void *deleted);

#else // big stacks: the compiler runs on the task's own

static inline bool fmrb_compile_stack_used_by(void *task) { (void)task; return false; }
static inline bool fmrb_compile_stack_hold(uint32_t ms) { (void)ms; return true; }
static inline void fmrb_compile_stack_release(void *deleted) { (void)deleted; }

#endif
