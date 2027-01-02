// Shared between the files of the app framework in main/app (fmrb_app.c,
// fmrb_app_pool.c, fmrb_app_task.c, fmrb_app_error.c, fmrb_app_window.c,
// fmrb_app_pack.c) and nowhere else. The public API is fmrb_app.h.
#pragma once

#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>

#include <picoruby.h>
#include <task.h>
#include <mruby/internal.h>
#include <mruby/throw.h>
#include <mruby/string.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/error.h>
#include <mruby/presym.h>
#include <mruby/variable.h>
#include "hal.h"
/* mrb_open_with_custom_alloc: picoruby-machine's since picoruby c86fc07b
   (picoruby.h names it only where PICORB_ALLOC_ESTALLOC is defined, which
   the CMake side does not define) */
#include "estalloc_mruby.h"
#include "picoruby_fmrb_app.h"
#include "fmrb_hal.h"
#include "fmrb_rtos.h"
#include "fmrb_log.h"
#include "fmrb_printf.h"
#include "fmrb_app.h"
#include "fmrb_app_uart.h"
#if !defined(FMRB_PLATFORM_HOSTED)
#include "fmrb_midi_serial.h"
#endif
#include "fmrb_mem.h"
/* The Spinel runtime component is in every build (the sample gems always use
   it), so the header is too: the gem release on app exit needs it whatever
   engine the kernel and desktop run on. The exc-stack high-water for the stats
   dump is only there when one of those VMs is Spinel. */
#include "fmrb_spinel_host.h"
#if defined(FMRB_KERNEL_ENGINE_SPINEL) || defined(FMRB_APP_ENGINE_DESKTOP_SPINEL)
#define FMRB_HAVE_SPINEL_HOST 1
#endif
#include "fmrb_task_config.h"
#include "fmrb_attr.h"
#include "fmrb_kernel.h"
#ifndef CONFIG_IDF_TARGET_LINUX
#include "esp_heap_caps.h"
#endif
#include "fmrb_lua.h"
#include "fmrb_app_shell.h"
#ifdef FMRB_HAVE_WASM
#include "fmrb_wasm.h"
#endif
#include "fmrb_mp.h"
#include "fmrb_basic.h"
#include "fmrb_basic_gfx.h"
#include "fmrb_transport.h"
#include "fmrb_link_protocol.h"
#include "audio_commands.h"
#include "fmrb_gfx.h"
#include "fmrb_app_canvas.h"
#include "fmrb_gfx_cmd.h"
#include "fmrb_gfx_msg.h"
#include "fmrb_msg.h"
#include "host_task.h"
#ifdef FMRB_HAVE_CHECKPOINT
#include "fmrb_app_checkpoint.h"
#endif
#ifndef CONFIG_IDF_TARGET_LINUX
#include "hw_proxy.h"
#endif

// Forward declaration for estalloc helper function
extern int mrb_get_estalloc_stats(void* est_ptr, size_t* total, size_t* used, size_t* free, int32_t* frag);
extern int mrb_get_estalloc_usage(void* est_ptr, size_t* peak, size_t* largest_free,
                                  size_t* last_fail, size_t* fails);

// fmrb_app_pool.c: the context pool and its lock, the state machine
extern fmrb_app_task_context_t g_ctx_pool[FMRB_MAX_APPS];
extern fmrb_semaphore_t g_ctx_lock;
extern volatile uint32_t g_proc_generation;
const char* state_str(fmrb_proc_state_t state);
bool transition_state(fmrb_app_task_context_t* ctx, fmrb_proc_state_t new_state);

// fmrb_app_task.c: the app task and its VM
void app_task_main(void* arg);
void app_task_test(void* arg);
void destroy_vm(fmrb_app_task_context_t* ctx, bool forced);
// The script text a deleted task still had (forced kill)
void fmrb_app_script_free(fmrb_app_task_context_t *ctx);
void release_spinel_gems(fmrb_app_task_context_t* ctx, fmrb_task_handle_t task);
void log_pool_usage(const fmrb_app_task_context_t *ctx, const char *when, bool as_error);

// fmrb_app_grow.c: pages for running apps' pools (doc/vm_mem_pages)
void fmrb_app_grow_init(void);

// fmrb_app_error.c: the last error and the kernel notifications
#define FMRB_ERROR_BUF_SIZE 1024
extern char s_last_error_msg[FMRB_ERROR_BUF_SIZE];
void set_last_error(fmrb_app_task_context_t *ctx, const char *plain_msg, mrb_state *mrb);
// The place of the error set_last_error was just given (it clears the place).
// No place is kept for a path that is not absolute or does not fit.
void set_last_error_place(const char *path, size_t path_len, int line);
void notify_error_to_kernel(fmrb_app_task_context_t *ctx);
bool report_mruby_result(fmrb_app_task_context_t* ctx, mrb_value task);

// fmrb_app_window.c: the hit shapes of frameless windows, one per slot
extern uint16_t g_hit_shape_len[FMRB_MAX_APPS];
// Move and resize a window in one step (not below the app's smallest size:
// the context says what it got), and tell its app about the new size. Both
// with g_ctx_lock held, for a RUNNING / SUSPENDED app with a window; the first
// does not tell the app, so the caller can note the result before the app
// redraws (fmrb_app_layout.c).
void fmrb_app_place_window_locked(fmrb_app_task_context_t *ctx, uint16_t x, uint16_t y,
                                  uint16_t width, uint16_t height);
void fmrb_app_tell_resized_locked(const fmrb_app_task_context_t *ctx);
