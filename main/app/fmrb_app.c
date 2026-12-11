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

static const char *TAG = "fmrb_app";

// Max script file size (configurable)
#define MAX_SCRIPT_FILE_SIZE (64 * 1024)  // 64KB

/**
 * Drain APP_CONTROL messages and latch should_exit on stop/exit commands.
 * Used by Lua/Basic runtimes that don't otherwise process kernel messages.
 *
 * Msgpack payload matched: fixmap(1) "cmd" str => "stop" or "exit" str.
 *   {"cmd":"stop"} -> 0x81 0xA3 'cmd' 0xA4 'stop'  (10 bytes)
 *   {"cmd":"exit"} -> 0x81 0xA3 'cmd' 0xA4 'exit'  (10 bytes)
 */
bool fmrb_app_note_control_payload(fmrb_app_task_context_t* ctx, uint8_t msg_type,
                                   const uint8_t* payload, uint32_t size) {
    if (!ctx || !payload) return false;
    if (msg_type != (uint8_t)FMRB_MSG_TYPE_APP_CONTROL || size < 10) {
        return false;
    }
    if (payload[0] != 0x81 || payload[1] != 0xA3 ||
        memcmp(&payload[2], "cmd", 3) != 0 || payload[5] != 0xA4) {
        return false;
    }
    const uint8_t* cmd = &payload[6];
    if (memcmp(cmd, "stop", 4) == 0 || memcmp(cmd, "exit", 4) == 0) {
        ctx->should_exit = true;
        // Asked to end, so this is not a crash. The mruby apps mark themselves
        // from FmrbApp#stop; this is the same mark for the runtimes that only
        // poll (Lua, BASIC).
        ctx->expected_stop = true;
        return true;
    }
    return false;
}

bool fmrb_app_poll_exit_signal(fmrb_app_task_context_t* ctx) {
    if (!ctx) return false;
    if (ctx->should_exit) return true;

    fmrb_msg_t msg;
    while (fmrb_msg_receive(ctx->app_id, &msg, 0) == FMRB_OK) {
        fmrb_app_note_control_payload(ctx, (uint8_t)msg.type, msg.data, msg.size);
    }
    return ctx->should_exit;
}

// ============================================================================
// Global state (zero-initialized at boot)
// ============================================================================

// Fixed-size context pool (PSRAM - no DMA dependency)
FMRB_EXT_RAM_BSS_ATTR static fmrb_app_task_context_t g_ctx_pool[FMRB_MAX_APPS];

// Every slot index this file computes has to land inside the pool above, so the
// process id range and the pool size are required to agree. They drifted apart
// once (the enum named six user apps, the pool held three) and a spawn wrote
// past the end of the pool.
_Static_assert(PROC_ID_USER_APP_END == FMRB_MAX_APPS,
               "user app slots must fill g_ctx_pool exactly");
_Static_assert(PROC_ID_MAX == FMRB_MAX_APPS,
               "every process id must have a context slot");
_Static_assert(PROC_ID_USER_APP0 == FMRB_SYSTEM_PROC_COUNT,
               "fmrb_limits.h derives the user app count from this offset");

// Mutex for protecting context pool access
static fmrb_semaphore_t g_ctx_lock = NULL;

// Bumped on every process state transition. UI polls (taskbar) read it via
// FmrbApp.ps_gen to skip the allocating FmrbApp.ps call while nothing changed.
static volatile uint32_t g_proc_generation = 0;

// Bumped whenever a window's place changes (fmrb_app_window_list_gen). In
// PSRAM with the pool it describes: internal RAM does not grow for it.
FMRB_EXT_RAM_BSS_ATTR static volatile uint32_t g_window_gen;

// The hit shapes of frameless windows, one per slot (fmrb_app_set_hit_shape,
// doc/frameless_window/ W3b). PSRAM, under g_ctx_lock; a slot's is withdrawn
// when the slot is handed out again.
FMRB_EXT_RAM_BSS_ATTR static uint8_t g_hit_shape[FMRB_MAX_APPS][FMRB_HIT_SHAPE_MAX];
FMRB_EXT_RAM_BSS_ATTR static uint16_t g_hit_shape_len[FMRB_MAX_APPS];

// State transition strings for debugging
static const char* state_names[] = {
    "FREE", "INIT", "RUNNING", "SUSPENDED", "STOPPING"
};

// ============================================================================
// Internal helpers
// ============================================================================

/**
 * Get human-readable state name
 */
static inline const char* state_str(fmrb_proc_state_t state) {
    return (state >= 0 && state < sizeof(state_names)/sizeof(state_names[0]))
           ? state_names[state] : "UNKNOWN";
}

/**
 * Validate state transition
 */
static bool is_valid_transition(fmrb_proc_state_t from, fmrb_proc_state_t to) {
    // State machine: FREE -> INIT -> RUNNING <-> SUSPENDED
    //                                RUNNING -> STOPPING -> FREE
    switch (from) {
        case PROC_STATE_FREE:
            return (to == PROC_STATE_INIT);
        case PROC_STATE_INIT:
            // FREE is the rollback for a setup that failed; STOPPING is the
            // forced kill of an app that wedged inside create_vm.
            return (to == PROC_STATE_RUNNING || to == PROC_STATE_FREE ||
                    to == PROC_STATE_STOPPING);
        case PROC_STATE_RUNNING:
            return (to == PROC_STATE_SUSPENDED || to == PROC_STATE_STOPPING);
        case PROC_STATE_SUSPENDED:
            return (to == PROC_STATE_RUNNING || to == PROC_STATE_STOPPING);
        case PROC_STATE_STOPPING:
            return (to == PROC_STATE_FREE);
        default:
            return false;
    }
}

/**
 * Atomic state transition (must hold g_ctx_lock)
 */
static bool transition_state(fmrb_app_task_context_t* ctx, fmrb_proc_state_t new_state) {
    if (!is_valid_transition(ctx->state, new_state)) {
        FMRB_LOGW(TAG, "[%s gen=%u] Invalid transition %s -> %s",
                 ctx->app_name, ctx->gen, state_str(ctx->state), state_str(new_state));
        return false;
    }

    FMRB_LOGI(TAG, "[%s gen=%u] State: %s -> %s",
             ctx->app_name, ctx->gen, state_str(ctx->state), state_str(new_state));
    ctx->state = new_state;
    g_proc_generation++;
    return true;
}

uint32_t fmrb_app_proc_generation(void)
{
    return g_proc_generation;
}

/**
 * @brief Inspect mrc_irep structure for debugging
 */
static void inspect_irep(mrb_state *mrb, const char* app_name, const mrc_irep *irep,
                         const void* script_buf_start, const void* script_buf_end)
{
    if (!irep) {
        FMRB_LOGE(TAG, "[%s] IREP is NULL!", app_name);
        return;
    }

    FMRB_LOGD(TAG, "[%s] === IREP Inspection ===", app_name);
    FMRB_LOGD(TAG, "[%s] irep=%p", app_name, irep);
    FMRB_LOGD(TAG, "[%s] nlocals=%u, nregs=%u, clen=%u, flags=0x%02x",
              app_name, irep->nlocals, irep->nregs,
              irep->clen, irep->flags);
    FMRB_LOGD(TAG, "[%s] iseq=%p", app_name, irep->iseq);
    FMRB_LOGD(TAG, "[%s] pool=%p (plen=%u)", app_name, irep->pool, irep->plen);
    FMRB_LOGD(TAG, "[%s] syms=%p (slen=%u)", app_name, irep->syms, irep->slen);
    FMRB_LOGD(TAG, "[%s] reps=%p (rlen=%u)", app_name, irep->reps, irep->rlen);

    // Check symbol table validity - show first 5 symbols
    if (irep->syms && irep->slen > 0) {
        FMRB_LOGD(TAG, "[%s] Symbol table (slen=%u, first 5):", app_name, irep->slen);
        for (int i = 0; i < 5 && i < irep->slen; i++) {
            mrb_sym sym = irep->syms[i];
            const char* name = mrb_sym_name(mrb, sym);
            FMRB_LOGD(TAG, "[%s]   syms[%d] = %u ('%s')",
                      app_name, i, sym, name ? name : "NULL");
        }
    } else {
        FMRB_LOGW(TAG, "[%s] Symbol table is NULL or empty (slen=%u)", app_name, irep->slen);
    }

    // Check pool content
    if (irep->pool && irep->plen > 0) {
        FMRB_LOGD(TAG, "[%s] Pool (plen=%u, first 3):", app_name, irep->plen);
        for (int i = 0; i < 3 && i < irep->plen; i++) {
            const mrc_pool_value *pv = &irep->pool[i];
            uint32_t tt = pv->tt;
            uint32_t type = tt & 0x7;  // Lower 3 bits = type
            FMRB_LOGD(TAG, "[%s]   pool[%d] type=%u (tt=0x%08x)", app_name, i, type, tt);
            if (type == 0 || type == 2) {  // IREP_TT_STR or IREP_TT_SSTR
                const char* str = pv->u.str;
                bool in_script_buf = false;
                if (script_buf_start && script_buf_end && str) {
                    in_script_buf = (str >= (const char*)script_buf_start &&
                                    str < (const char*)script_buf_end);
                }
                FMRB_LOGD(TAG, "[%s]     -> string_ptr=%p, in_script_buf=%s, content=\"%s\"",
                          app_name, (void*)str, in_script_buf ? "YES" : "NO", str ? str : "NULL");
            }
        }
    } else {
        FMRB_LOGD(TAG, "[%s] Pool is NULL or empty (plen=%u)", app_name, irep->plen);
    }

    // Show first 10 instruction bytes
    if (irep->iseq) {
        FMRB_LOGD(TAG, "[%s] First 10 iseq bytes: %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x",
                  app_name,
                  irep->iseq[0], irep->iseq[1], irep->iseq[2], irep->iseq[3], irep->iseq[4],
                  irep->iseq[5], irep->iseq[6], irep->iseq[7], irep->iseq[8], irep->iseq[9]);
    } else {
        FMRB_LOGW(TAG, "[%s] iseq is NULL", app_name);
    }

    FMRB_LOGD(TAG, "[%s] === End IREP Inspection ===", app_name);
}

/**
 * TLS destructor - called automatically when task is deleted
 * Note: Resources are already cleaned up in app_task_entry() before fmrb_task_delete()
 */
static void tls_destructor(int idx, void* pv) {
    (void)idx;
    (void)pv;
    // IMPORTANT: Do not call ESP_LOGI or any FreeRTOS API here.
    // ESP-IDF doc: "Deletion Callbacks should never attempt to block"
    // On SMP, calling FreeRTOS primitives from TLS destructor can corrupt
    // scheduler state and crash in prvSelectHighestPriorityTaskSMP.
    // All resource cleanup is performed in app_task_main() before fmrb_task_delete().
}

/**
 * Allocate context slot (must hold g_ctx_lock)
 */
/* Per-run state that must not survive into the next app in this slot. The
   slot is zeroed when it is freed, but not every exit path gets there, so a
   run has to start from a known state as well: started_notified surviving a
   reuse silently suppressed the "app started" report for the second and every
   later app in that slot.

   parked is the same kind of leftover and a dangerous one: the reapers free a
   slot without zeroing it, so the previous occupant's parked=true was still
   there when the next app in the slot was killed. fmrb_app_kill took STOPPING
   plus that stale flag for "parked" and deleted the task in the middle of its
   last log line, which kept the log lock for good and froze every task that
   logs (NARYAv3, doc/checkpoint/report/s3_board.md).

   expected_stop too: an app that was asked to end left it set, and the next
   app in the slot then crashed without a crash report, taken for one more
   requested stop. */
static void reset_ctx_run_state(fmrb_app_task_context_t* ctx) {
    g_hit_shape_len[ctx - g_ctx_pool] = 0;
    ctx->started_notified = false;
    ctx->app_instance_made = false;
    ctx->shell = NULL;
    ctx->parked = false;
    ctx->expected_stop = false;
    memset(ctx->gfx_drawers, 0, sizeof(ctx->gfx_drawers));
}

/* Is a user app pool held? (must hold g_ctx_lock)

   A pool belongs to the slot it was handed to until that slot is FREE again,
   which is after the app's task is gone: its VM heap is in the pool until the
   very end, and a forced kill releases it from another task. So there is no
   flag to keep in step with the exit paths -- the slots are the record. */
static bool user_pool_busy(int32_t id) {
    for (int32_t i = PROC_ID_USER_APP0; i < PROC_ID_USER_APP_END; i++) {
        const fmrb_app_task_context_t* c = &g_ctx_pool[i];
        if (c->state != PROC_STATE_FREE && (int32_t)c->mempool_id == id) {
            return true;
        }
    }
    return false;
}

static bool all_user_pools_busy(void) {
    for (int32_t id = POOL_ID_USER_APP0; id < POOL_ID_USER_APP0 + FMRB_USER_APP_POOL_COUNT; id++) {
        if (!user_pool_busy(id)) return false;
    }
    for (int32_t id = POOL_ID_USER_APP_LARGE; id < POOL_ID_USER_APP_LARGE + FMRB_USER_APP_LARGE_POOL_COUNT; id++) {
        if (!user_pool_busy(id)) return false;
    }
    return true;
}

/* The pool for a user app being spawned, or -1 (must hold g_ctx_lock).

   large_memory takes a free large pool. Anything else takes a free ordinary
   pool and, when they are all busy, a free large one: on the S3 there is one
   ordinary pool and two large ones (fmrb_mem_config.h), and three small apps
   should still run side by side. Elsewhere there is an ordinary pool per slot,
   so a slot that is free always finds one. */
static int32_t pick_user_pool(bool large_memory) {
    if (!large_memory) {
        for (int32_t id = POOL_ID_USER_APP0; id < POOL_ID_USER_APP0 + FMRB_USER_APP_POOL_COUNT; id++) {
            if (!user_pool_busy(id)) return id;
        }
    }
    for (int32_t id = POOL_ID_USER_APP_LARGE; id < POOL_ID_USER_APP_LARGE + FMRB_USER_APP_LARGE_POOL_COUNT; id++) {
        if (!user_pool_busy(id)) return id;
    }
    return -1;
}

/* Is there internal RAM to start this app with?
 *
 * The slot count is a ceiling; what actually decides how many apps fit is
 * memory, and internal RAM is what runs out first -- an app's task stack lives
 * there (16 KB by default, up to 64 KB via task_stack_kb) while its VM heap and
 * canvases are in PSRAM. Measured on a Tab5, a running app holds its stack plus
 * about 4 KB of queue, TCB and semaphores.
 *
 * Two questions, and they are asked of different numbers:
 *
 *   contiguous -- only the task stack is a single allocation (fmrb_task_create_ex
 *     hands it to xTaskCreate as one block; the TCB, the semaphore and the
 *     message queue are separate small ones). So the largest free block has to
 *     hold the STACK ALONE. Charging it the overhead as well refuses starts that
 *     would have worked: on a Tab5 whose heap has aged through a few launches the
 *     largest block sits at 31,744 B, which holds the editor's 24 KB stack but is
 *     1 KB short of stack + 8 KB (2026-09-07; the numbers and the reasoning are
 *     in doc/reference/internal_ram_budget.md).
 *
 *   total -- the machine has to keep working afterwards, so the stack, the
 *     overhead and a margin all have to come out of the free total.
 *
 * The margin is a floor for the rest of the machine, not a guarantee: WiFi and
 * the remote desktop alone move internal RAM by tens of KB while an app runs.
 */
#ifndef CONFIG_IDF_TARGET_LINUX
static bool app_internal_ram_available(const fmrb_spawn_attr_t* attr)
{
    size_t stack_need = (size_t)attr->stack_words;
    size_t total_need = stack_need + FMRB_APP_SPAWN_OVERHEAD;
    size_t largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    size_t freed = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    // The floor comes from system_conf.toml (app_spawn_margin_kb) so it can
    // be tuned per machine; the build constant is only the default and the
    // fallback for a spawn that somehow precedes the config load.
    const fmrb_system_config_t *cfg = fmrb_kernel_get_config();
    size_t margin = cfg ? (size_t)cfg->app_spawn_margin_kb * 1024
                        : (size_t)FMRB_APP_SPAWN_MARGIN;

    if (largest < stack_need) {
        FMRB_LOGW(TAG, "[%s] refused: largest internal block %zu < %zu (task stack, one block)",
                  attr->name ? attr->name : "?", largest, stack_need);
        return false;
    }
    if (freed < total_need + margin) {
        FMRB_LOGW(TAG, "[%s] refused: internal free %zu < %zu (need %zu + margin %zu)",
                  attr->name ? attr->name : "?", freed,
                  total_need + margin, total_need, margin);
        return false;
    }
    FMRB_LOGI(TAG, "[%s] internal RAM ok: free=%zu largest=%zu need=%zu (stack %zu)",
              attr->name ? attr->name : "?", freed, largest, total_need, stack_need);
    return true;
}
#else
static bool app_internal_ram_available(const fmrb_spawn_attr_t* attr)
{
    (void)attr;   // The simulation runs on a host heap; nothing to ration.
    return true;
}
#endif

static int32_t alloc_ctx_index(fmrb_proc_id_t requested_id, enum FMRB_APP_TYPE app_type) {
    // For fixed IDs, use that slot directly
    if (requested_id >= 0 && requested_id < FMRB_MAX_APPS) {
        if (g_ctx_pool[requested_id].state == PROC_STATE_FREE) {
            g_ctx_pool[requested_id].gen++;  // Increment generation
            reset_ctx_run_state(&g_ctx_pool[requested_id]);
            return requested_id;
        }
        FMRB_LOGW(TAG, "Requested slot %d already in use (state=%s)",
                 requested_id, state_str(g_ctx_pool[requested_id].state));
        return -1;
    }

    // For USER_APP, search only in USER_APP slot range
    int32_t start_idx = 0;
    int32_t end_idx = FMRB_MAX_APPS;

    if (app_type == APP_TYPE_USER_APP) {
        start_idx = PROC_ID_USER_APP0;
        end_idx = PROC_ID_USER_APP_END;  // NOT PROC_ID_MAX: see fmrb_task_config.h
        // system_conf.toml's max_apps is the policy under the build ceiling.
        // Applied here rather than in any one caller because this is the only
        // place a slot is handed out, so no spawn path can go around it.
        const fmrb_system_config_t* sys_config = fmrb_kernel_get_config();
        if (sys_config && sys_config->max_apps < end_idx) {
            end_idx = sys_config->max_apps;
        }
    }

    // Find first free slot in the appropriate range
    for (int32_t i = start_idx; i < end_idx; i++) {
        if (g_ctx_pool[i].state == PROC_STATE_FREE) {
            g_ctx_pool[i].gen++;
            reset_ctx_run_state(&g_ctx_pool[i]);
            return i;
        }
    }

    FMRB_LOGE(TAG, "No free context slots available for app_type=%d", app_type);
    return -1;
}

/**
 * Free context slot (must hold g_ctx_lock)
 */
static void free_ctx_index(int32_t idx) {
    if (idx < 0 || idx >= FMRB_MAX_APPS) return;

    fmrb_app_task_context_t* ctx = &g_ctx_pool[idx];

    // Zero out context (keep gen counter)
    uint32_t gen = ctx->gen;
    memset(ctx, 0, sizeof(*ctx));
    ctx->gen = gen;
    ctx->app_id = idx;
    ctx->state = PROC_STATE_FREE;
}

// ============================================================================
// App task main loop
// ============================================================================

// What follows every mruby app file (see report_autostart_refusal).
// load_script_file leaves room for it after the file.
#define AUTOSTART_CALL \
    "\n(__fmrb_app = FmrbApp._app_to_start).is_a?(Class) ? __fmrb_app.new.start : __fmrb_app\n"

static char* load_script_file(const char* filepath, size_t* out_size) {
    fmrb_file_t file = NULL;
    char* buffer = NULL;
    uint32_t file_size = 0;
    size_t bytes_read = 0;
    fmrb_err_t ret;

    // Open file
    ret = fmrb_hal_file_open(filepath, FMRB_O_RDONLY, &file);
    if (ret != FMRB_OK) {
        FMRB_LOGE(TAG, "Failed to open script file: %s", filepath);
        return NULL;
    }

    // Get file size
    ret = fmrb_hal_file_size(file, &file_size);
    if (ret != FMRB_OK) {
        FMRB_LOGE(TAG, "Failed to get file size: %s", filepath);
        fmrb_hal_file_close(file);
        return NULL;
    }

    // Check size limit
    if (file_size > MAX_SCRIPT_FILE_SIZE) {
        FMRB_LOGE(TAG, "Script file too large: %u bytes (max: %d)",
                 file_size, MAX_SCRIPT_FILE_SIZE);
        fmrb_hal_file_close(file);
        return NULL;
    }

    // Allocate buffer (+1 for null terminator, and room for AUTOSTART_CALL)
    buffer = (char*)fmrb_sys_malloc(file_size + 1 + sizeof(AUTOSTART_CALL));
    if (!buffer) {
        FMRB_LOGE(TAG, "Failed to allocate buffer for script file");
        fmrb_hal_file_close(file);
        return NULL;
    }

    // Read file
    ret = fmrb_hal_file_read(file, buffer, file_size, &bytes_read);
    if (ret != FMRB_OK || bytes_read != file_size) {
        FMRB_LOGE(TAG, "Failed to read script file (expected %u, got %zu)",
                 file_size, bytes_read);
        fmrb_sys_free(buffer);
        fmrb_hal_file_close(file);
        return NULL;
    }

    // Null terminate
    buffer[file_size] = '\0';

    fmrb_hal_file_close(file);

    if (out_size) {
        *out_size = file_size;
    }

    return buffer;
}

// ============================================================================
// VM lifecycle helper functions
// ============================================================================

/*
 * One line on the app's VM pool. An allocation fails when no single free
 * block is large enough, so "largest" is printed next to "free": a pool with
 * most of itself free can still refuse a 32 KB string when the compile has
 * left it in pieces (doc/reference/app_memory.md).
 */
static void log_pool_usage(const fmrb_app_task_context_t *ctx, const char *when, bool as_error)
{
    size_t total = 0, used = 0, free_bytes = 0, peak = 0, largest = 0, last_fail = 0, fails = 0;
    int32_t frag = 0;
    if (!ctx->est ||
        mrb_get_estalloc_stats(ctx->est, &total, &used, &free_bytes, &frag) != 0 ||
        mrb_get_estalloc_usage(ctx->est, &peak, &largest, &last_fail, &fails) != 0) {
        return;
    }
    if (as_error) {
        FMRB_LOGE(TAG, "[%s] VM pool %s: total=%zu used=%zu free=%zu largest_free=%zu peak=%zu "
                  "frag=%d failed_request=%zu fails=%zu",
                  ctx->app_name, when, total, used, free_bytes, largest, peak, (int)frag,
                  last_fail, fails);
    } else {
        FMRB_LOGI(TAG, "[%s] VM pool %s: total=%zu used=%zu free=%zu largest_free=%zu peak=%zu frag=%d",
                  ctx->app_name, when, total, used, free_bytes, largest, peak, (int)frag);
    }
}

/**
 * Create mruby VM instance
 * @return 0 on success, -1 on error
 */
static int create_vm_mruby(fmrb_app_task_context_t* ctx) {
    void* pool_ptr = fmrb_get_mempool_ptr(ctx->mempool_id);
    size_t pool_size = fmrb_get_mempool_size(ctx->mempool_id);
    FMRB_LOGI(TAG, "[%s] mempool_id=%d, ptr=%p, size=%zu",
              ctx->app_name, ctx->mempool_id, pool_ptr, pool_size);
    fmrb_mempool_check_pointer(pool_ptr);

    ctx->mrb = mrb_open_with_custom_alloc(pool_ptr, pool_size);
    FMRB_LOGD(TAG, "[%s] mrb_open_with_custom_alloc returned: %p", ctx->app_name, ctx->mrb);

    if (!ctx->mrb) {
        FMRB_LOGE(TAG, "[%s] Failed to open mruby VM", ctx->app_name);
        return -1;
    }

    // Register VM to tick manager after successful creation.
    // (Renamed from hal_register_vm: the tick manager moved from picoruby-machine
    //  to mruby-task's freertos HAL port as part of the case-D consolidation.)
    mrb_hal_task_register_vm(ctx->mrb);

#ifdef FMRB_HAVE_CHECKPOINT
    // A movable app (and an image to restore) gets mruby-checkpoint set up
    // before any program code runs (doc/checkpoint); other VMs are untouched.
    fmrb_app_checkpoint_vm_opened(ctx);
#endif

    FMRB_LOGI(TAG, "[%s] mruby VM created successfully", ctx->app_name);
    return 0;
}

/**
 * Create Lua VM instance
 * @return 0 on success, -1 on error
 */
static int create_vm_lua(fmrb_app_task_context_t* ctx) {
    ctx->lua = fmrb_lua_newstate(ctx);
    if (!ctx->lua) {
        FMRB_LOGE(TAG, "[%s] Failed to open Lua VM", ctx->app_name);
        return -1;
    }
    fmrb_lua_openlibs(ctx->lua);

    FMRB_LOGI(TAG, "[%s] Lua VM created with mempool=%d",
              ctx->app_name, ctx->mempool_id);
    return 0;
}

// Last error buffer (PSRAM on ESP32)
#define FMRB_ERROR_BUF_SIZE 1024
static char s_last_error_name[32] = {0};
#ifndef CONFIG_IDF_TARGET_LINUX
FMRB_EXT_RAM_BSS_ATTR static char s_last_error_msg[FMRB_ERROR_BUF_SIZE];
#else
static char s_last_error_msg[FMRB_ERROR_BUF_SIZE];
#endif

const char* fmrb_app_get_last_error_name(void) { return s_last_error_name; }
const char* fmrb_app_get_last_error_msg(void) { return s_last_error_msg; }

void fmrb_app_dump_vm_pools(void)
{
    // Same locking as fmrb_app_ps: est must not be read while an exiting app
    // clears it or a spawn reassigns the slot. The rows are snapshotted under
    // the lock and printed after releasing it, because the printing yields
    // between lines (a few ms of UART each) and a lock must not be held
    // across deliberate delays -- spawn/exit and FmrbApp.ps block on it.
    struct {
        char name[24];
        const char *vm;
        unsigned used, free_bytes, total, peak, largest;
        int frag;
        char exc_hw[12];
    } rows[FMRB_MAX_APPS];
    int count = 0;

    // One slot per lock hold: the stats call walks the pool's free list,
    // which for a fragmented 1 MB pool is the expensive part of this dump.
    // Locking per slot keeps each hold bounded and lets the yield below run
    // without holding the lock.
    for (int i = 0; i < FMRB_MAX_APPS; i++) {
        fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
        fmrb_app_task_context_t *ctx = &g_ctx_pool[i];
        if (ctx->state == PROC_STATE_FREE || !ctx->est) {
            fmrb_semaphore_give(g_ctx_lock);
            continue;
        }
        size_t total = 0, used = 0, free_bytes = 0;
        int32_t frag = 0;
        if (mrb_get_estalloc_stats(ctx->est, &total, &used, &free_bytes, &frag) != 0) {
            fmrb_semaphore_give(g_ctx_lock);
            continue;
        }
        /* NATIVE = a Spinel instance: it aborts the whole firmware through
           sp_oom_die when its pool cannot satisfy an allocation, so its headroom
           is the number to watch. ExcHW = begin/catch stack depth high-waters
           (Spinel only), the observations SP_EXC_STACK_MAX is sized from. */
        fmrb_snprintf(rows[count].name, sizeof(rows[count].name), "%s", ctx->app_name);
        rows[count].vm = ctx->vm_type == FMRB_VM_TYPE_NATIVE ? "spx" : "mrb";
        rows[count].used = (unsigned)used;
        rows[count].free_bytes = (unsigned)free_bytes;
        rows[count].total = (unsigned)total;
        rows[count].frag = (int)frag;
        size_t peak = 0, largest = 0, last_fail = 0, fails = 0;
        if (mrb_get_estalloc_usage(ctx->est, &peak, &largest, &last_fail, &fails) != 0) {
            peak = largest = 0;
        }
        rows[count].peak = (unsigned)peak;
        rows[count].largest = (unsigned)largest;
        rows[count].exc_hw[0] = '-';
        rows[count].exc_hw[1] = '\0';
#ifdef FMRB_HAVE_SPINEL_HOST
        if (ctx->vm_type == FMRB_VM_TYPE_NATIVE) {
            int exc_hw = 0, catch_hw = 0;
            if (fmrb_spinel_instance_exc_hw(ctx->est, &exc_hw, &catch_hw) == 0) {
                fmrb_snprintf(rows[count].exc_hw, sizeof(rows[count].exc_hw), "%d/%d", exc_hw, catch_hw);
            }
        }
#endif
        count++;
        fmrb_semaphore_give(g_ctx_lock);
        /* The walk above is CPU-bound at this task's priority; let the apps
           run between slots. */
        fmrb_task_delay_ms(1);
    }

    FMRB_LOGI(TAG, "--- VM Pools ---");
    FMRB_LOGI(TAG, "%-16s %4s %8s %8s %8s %8s %8s %5s %6s",
              "Name", "VM", "Used", "Free", "Total", "Peak", "Largest", "Frag", "ExcHW");
    for (int i = 0; i < count; i++) {
        FMRB_LOGI(TAG, "%-16s %4s %8u %8u %8u %8u %8u %4d%% %6s",
                  rows[i].name, rows[i].vm,
                  rows[i].used, rows[i].free_bytes, rows[i].total,
                  rows[i].peak, rows[i].largest, rows[i].frag,
                  rows[i].exc_hw);
        /* See fmrb_task_dump_status: one line of synchronous UART is a few
           ms above every app's priority; yield so they run between lines. */
        fmrb_task_delay_ms(1);
    }
    FMRB_LOGI(TAG, "----------------");
#ifdef FMRB_HAVE_WASM
    /* The wasm runtime's shared pool and each wasm app's linear memory are
       not in the VM pools above. */
    fmrb_wasm_dump_stats();
#endif
}

// Store error with backtrace into static buffer
static void set_last_error(fmrb_app_task_context_t *ctx, const char *plain_msg, mrb_state *mrb)
{
    strncpy(s_last_error_name, ctx->app_name, sizeof(s_last_error_name) - 1);
    s_last_error_name[sizeof(s_last_error_name) - 1] = '\0';

    size_t pos = 0;
    pos += fmrb_snprintf(s_last_error_msg + pos, FMRB_ERROR_BUF_SIZE - pos, "%s", plain_msg);

    // Append backtrace if exception is available
    if (mrb && mrb->exc) {
        mrb_value bt = mrb_exc_backtrace(mrb, mrb_obj_value(mrb->exc));
        if (mrb_array_p(bt)) {
            mrb_int bt_len = RARRAY_LEN(bt);
            for (mrb_int i = 0; i < bt_len && pos < FMRB_ERROR_BUF_SIZE - 2; i++) {
                mrb_value line = mrb_ary_ref(mrb, bt, i);
                if (mrb_string_p(line)) {
                    pos += fmrb_snprintf(s_last_error_msg + pos, FMRB_ERROR_BUF_SIZE - pos,
                                   "\n%s", RSTRING_PTR(line));
                }
            }
        }
    }
}

// Send lightweight error notification to kernel
// Full error details are in static buffer, kernel reads via fmrb_app_get_last_error_*
static void notify_error_to_kernel(fmrb_app_task_context_t *ctx)
{
    fmrb_msg_t msg = {
        .type = FMRB_MSG_TYPE_APP_CONTROL,
        .src_pid = ctx->app_id,
    };

    uint8_t *data = msg.data;
    size_t pos = 0;

    // Map with 2 entries: {"cmd": "app_error", "name": app_name}
    data[pos++] = 0x82;

    // "cmd" => "app_error"
    data[pos++] = 0xA3;
    memcpy(&data[pos], "cmd", 3); pos += 3;
    data[pos++] = 0xA9;
    memcpy(&data[pos], "app_error", 9); pos += 9;

    // "name" => app_name
    size_t name_len = strlen(ctx->app_name);
    if (name_len > 31) name_len = 31;
    data[pos++] = 0xA4;
    memcpy(&data[pos], "name", 4); pos += 4;
    data[pos++] = 0xA0 | (uint8_t)name_len;
    memcpy(&data[pos], ctx->app_name, name_len); pos += name_len;

    msg.size = pos;

    fmrb_err_t ret = fmrb_msg_send(PROC_ID_KERNEL, &msg, 100);
    if (ret != FMRB_OK) {
        FMRB_LOGW(TAG, "Failed to send error notification to kernel: %d", ret);
    }
}

// Tell the kernel the app is up. Sent from fmrb_app_canvas_create_main, the
// one point every runtime reaches only after its script is loaded and
// compiled, so the kernel can take down the "starting" indicator (and hand a
// fullscreen app the screen) at the moment there is something to show.
void fmrb_app_notify_started(fmrb_app_task_context_t *ctx)
{
    if (!ctx || ctx->started_notified) {
        return;
    }
    ctx->started_notified = true;

    fmrb_msg_t msg = {
        .type = FMRB_MSG_TYPE_APP_CONTROL,
        .src_pid = ctx->app_id,
    };

    uint8_t *data = msg.data;
    size_t pos = 0;

    // Map with 2 entries: {"cmd": "app_started", "pid": app_id}
    data[pos++] = 0x82;

    data[pos++] = 0xA3;
    memcpy(&data[pos], "cmd", 3); pos += 3;
    data[pos++] = 0xAB;
    memcpy(&data[pos], "app_started", 11); pos += 11;

    data[pos++] = 0xA3;
    memcpy(&data[pos], "pid", 3); pos += 3;
    // app_id is a slot index, well inside the 0-127 positive fixint range.
    data[pos++] = (uint8_t)(ctx->app_id & 0x7F);

    msg.size = pos;

    fmrb_err_t ret = fmrb_msg_send(PROC_ID_KERNEL, &msg, 100);
    if (ret != FMRB_OK) {
        FMRB_LOGW(TAG, "Failed to send started notification to kernel: %d", ret);
    }
}

/**
 * Create MicroPython VM instance
 *
 * Unlike the other runtimes this one can be refused: MicroPython keeps its VM
 * state in globals, so a second Python app has nowhere to run. That refusal is
 * routed to the error dialog rather than only the log, because from the
 * launcher it would otherwise look like the double-click did nothing.
 *
 * @return 0 on success, -1 on error
 */
static int create_vm_micropython(fmrb_app_task_context_t* ctx) {
    fmrb_err_t ret = fmrb_mp_acquire(ctx);
    if (ret == FMRB_ERR_BUSY) {
        FMRB_LOGE(TAG, "[%s] Another Python app is already running", ctx->app_name);
        set_last_error(ctx,
                       "Another Python app is already running.\n"
                       "Only one Python app can run at a time.", NULL);
        notify_error_to_kernel(ctx);
        return -1;
    }
    if (ret != FMRB_OK) {
        FMRB_LOGE(TAG, "[%s] Failed to acquire MicroPython: %d", ctx->app_name, (int)ret);
        return -1;
    }

    // Mark ownership as soon as the lock is held, not once the runtime is up:
    // destroy_vm() keys off this flag, and a forced kill of an app that wedged
    // inside fmrb_mp_start() has to release the instance lock too. Closing
    // early is explicitly supported (see fmrb_mp_close).
    ctx->mp_active = true;

    ret = fmrb_mp_start(ctx);
    if (ret != FMRB_OK) {
        FMRB_LOGE(TAG, "[%s] Failed to start MicroPython: %d", ctx->app_name, (int)ret);
        fmrb_mp_close(ctx);
        ctx->mp_active = false;
        return -1;
    }

    FMRB_LOGI(TAG, "[%s] MicroPython VM created with mempool=%d",
              ctx->app_name, ctx->mempool_id);
    return 0;
}

/**
 * How the program's Task ended, told the way every mruby app's end is told:
 * an uncaught exception goes to the log, the error dialog and the kernel.
 */
static bool report_mruby_result(fmrb_app_task_context_t* ctx, mrb_value task)
{
    // The scheduler files a task's uncaught exception away in the task's
    // result and clears mrb->exc (mruby-task task.c), so checking mrb->exc
    // alone reported "No exception detected" for a script that died on its
    // first line -- the app just vanished. Pull the filed exception back out
    // so it goes through the same reporting as any other.
    if (!ctx->mrb->exc && !mrb_nil_p(task)) {
        mrb_value task_result = mrb_task_value(ctx->mrb, task);
        if (mrb_obj_is_kind_of(ctx->mrb, task_result,
                               ctx->mrb->eException_class)) {
            ctx->mrb->exc = mrb_obj_ptr(task_result);
        }
    }

    if (ctx->mrb->exc) {
        if (ctx->mrb->exc == (struct RObject *)ctx->mrb->nomem_err) {
            log_pool_usage(ctx, "at NoMemoryError", true);
        }
        mrb_value exc_str = mrb_exc_get_output(ctx->mrb, (struct RObject *)ctx->mrb->exc);
        set_last_error(ctx, RSTRING_PTR(exc_str), ctx->mrb);
        FMRB_LOGE(TAG, "[%s] %s", ctx->app_name, s_last_error_msg);
        notify_error_to_kernel(ctx);
        mrb_print_error(ctx->mrb);
        return true;
    }
    FMRB_LOGI(TAG, "[%s] No exception detected", ctx->app_name);
    return false;
}

/*
 * A text held by the VM already (a String or a Symbol), without making one.
 * A Symbol's name may sit in mrb->symbuf, which the next symbol overwrites:
 * the caller copies it before reading another.
 */
static const char *held_text(mrb_state *mrb, mrb_value v, mrb_int *len)
{
    if (mrb_string_p(v)) {
        *len = RSTRING_LEN(v);
        return RSTRING_PTR(v);
    }
    if (mrb_symbol_p(v)) {
        return mrb_sym_name_len(mrb, mrb_symbol(v), len);
    }
    *len = 0;
    return NULL;
}

/*
 * The name of an exception's class, copied into buf, without making a
 * string: mrb_class_name builds one, and this runs when memory may have run
 * out. A named class keeps its name in __classname__ (a Symbol for a
 * top-level class, a String for a nested one); an anonymous class is shown
 * by the nearest named ancestor.
 */
static void exc_class_name(mrb_state *mrb, struct RObject *exc, char *buf, size_t size)
{
    for (struct RClass *c = mrb_class_real(exc->c); c; c = mrb_class_real(c->super)) {
        mrb_int len = 0;
        const char *name = held_text(mrb, mrb_obj_iv_get(mrb, (struct RObject *)c,
                                                         MRB_SYM(__classname__)), &len);
        if (name && len > 0) {
            fmrb_snprintf(buf, size, "%.*s", (int)len, name);
            return;
        }
    }
    fmrb_snprintf(buf, size, "Exception");
}

/*
 * mruby-task's hook (lib/upstream/patch/mruby/mruby-task.patch): a Task the
 * program made (Task.new) ended by an exception it did not handle. The
 * scheduler only files the exception away as the Task's result, so without
 * this the app said nothing and stopped answering whatever that Task served
 * (doc/launcher_curation/report/sh3.md, 6). Told the way the program's own
 * exception is (report_mruby_result): the log, set_last_error and the
 * kernel, which shows its error dialog. The app goes on; whether to make the
 * Task again is the app's to decide.
 *
 * Called from the scheduler, between two slices, when memory may have run
 * out (NoMemoryError): nothing here makes a VM object. The texts are the
 * ones the exception and the Task hold already, and no backtrace is read
 * (mrb_exc_backtrace builds an array).
 */
void mrb_task_ended_by_exception(mrb_state *mrb, const mrb_task *t, mrb_value exc)
{
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (!ctx || ctx->vm_type != FMRB_VM_TYPE_MRUBY || ctx->mrb != mrb) {
        return;
    }
    // The program's own Task: report_mruby_result tells it, with the
    // backtrace, once mrb_task_run returns.
    if (!mrb_nil_p(t->self) && mrb_obj_ptr(t->self) == ctx->mruby_program_task) {
        return;
    }

    struct RObject *eobj = mrb_obj_ptr(exc);
    char cls[48];
    exc_class_name(mrb, eobj, cls, sizeof(cls));

    char tname[32] = "";
    mrb_int len = 0;
    const char *p = held_text(mrb, t->name, &len);
    if (p && len > 0) {
        fmrb_snprintf(tname, sizeof(tname), " %.*s", (int)len, p);
    }

    struct RException *e = mrb_exc_ptr(exc);
    mrb_value mesg = e->mesg ? mrb_obj_value(e->mesg) : mrb_nil_value();
    p = mrb_string_p(mesg) ? held_text(mrb, mesg, &len) : NULL;
    if (!p) {
        p = cls;
        len = (mrb_int)strlen(cls);
    }

    bool nomem = mrb->nomem_err &&
                 mrb_obj_is_kind_of(mrb, exc, mrb_class_real(mrb->nomem_err->c));
    if (nomem) {
        log_pool_usage(ctx, "at NoMemoryError", true);
    }

    strncpy(s_last_error_name, ctx->app_name, sizeof(s_last_error_name) - 1);
    s_last_error_name[sizeof(s_last_error_name) - 1] = '\0';
    fmrb_snprintf(s_last_error_msg, FMRB_ERROR_BUF_SIZE, "Task%s ended: %s: %.*s",
                  tname, cls, (int)len, p);
    FMRB_LOGE(TAG, "[%s] %s", ctx->app_name, s_last_error_msg);

    // An app on its way out (asked to stop) gets no dialog: a Task that
    // falls over while its window is being taken down is in the log above.
    if (!ctx->expected_stop) {
        notify_error_to_kernel(ctx);
    }
}

/**
 * The app the file defines is started by the code in AUTOSTART_CALL after
 * the file's own code (doc/codebase_tidy, T3): appended to the source for a
 * file (load_script_file leaves room), and by the bytecode build
 * (main/ruby/autostart.rb) for a built-in app. It runs in the
 * program's own Task at the depth the start code at the foot of every app
 * file used to run, so nothing is left over -- no second Task, no deeper VM
 * stack, and the checkpoint's host task is still the program's.
 *
 * When FmrbApp._app_to_start could not pick a class, the program ends with
 * the reason as its value: tell it the way a crash is told (log, error
 * dialog), instead of the app not appearing at all.
 */
static void report_autostart_refusal(fmrb_app_task_context_t* ctx, mrb_value task)
{
    if (ctx->app_instance_made || mrb_nil_p(task)) {
        return;
    }
    mrb_value why = mrb_task_value(ctx->mrb, task);
    if (mrb_string_p(why)) {
        set_last_error(ctx, RSTRING_CSTR(ctx->mrb, why), NULL);
        FMRB_LOGE(TAG, "[%s] Not started: %s", ctx->app_name, s_last_error_msg);
        notify_error_to_kernel(ctx);
    }
}

#ifdef FMRB_HAVE_CHECKPOINT
/**
 * Restore an mruby checkpoint image (a .ckpt spawn) and run it on from where
 * it was written (doc/checkpoint; fmrb_app_checkpoint.c).
 * @return 0 on success, -1 on error
 */
static int execute_mruby_checkpoint(fmrb_app_task_context_t* ctx)
{
    char err[192];
    mrb_value task = mrb_nil_value();
    bool answered = false;
    if (fmrb_app_checkpoint_resume(ctx, &task, err, sizeof(err), &answered) != 0) {
        if (answered) {
            // A requested restore (a move): the requester has the reason and
            // the source app goes on, so this is not the user's failure to see
            // (no error dialog). A restart from an image in this program
            // (restart: true) has nobody to answer and is reported below.
            FMRB_LOGE(TAG, "[%s] %s (told the requester; no error dialog)", ctx->app_name, err);
            return -1;
        }
        set_last_error(ctx, err, NULL);
        FMRB_LOGE(TAG, "[%s] %s", ctx->app_name, s_last_error_msg);
        notify_error_to_kernel(ctx);
        return -1;
    }
    report_mruby_result(ctx, task);
    mrb_vm_ci_env_clear(ctx->mrb, ctx->mrb->c->cibase);
    return 0;
}
#endif

/**
 * Execute mruby script
 * @param ctx Task context
 * @param load_mode Load mode (bytecode or file)
 * @param load_data Pointer to bytecode or filepath string
 * @param[out] script_buffer_out Allocated script buffer (caller must free)
 * @param[out] need_free_out Flag indicating if buffer needs freeing
 * @return 0 on success, -1 on error
 */
static int execute_mruby_script(fmrb_app_task_context_t* ctx,
                                fmrb_load_mode_t load_mode,
                                void* load_data,
                                char** script_buffer_out,
                                bool* need_free_out) {
    mrc_irep *irep_obj = NULL;
    const unsigned char* irep_ptr = NULL;
    char* script_buffer = NULL;
    bool need_free_script = false;

    if (load_mode == FMRB_LOAD_MODE_BYTECODE) {
        // Load from bytecode (IREP)
        irep_ptr = (const unsigned char*)load_data;
        irep_obj = mrb_read_irep(ctx->mrb, irep_ptr);
        if (irep_obj == NULL) {
            FMRB_LOGE(TAG, "[%s] Failed to read IREP bytecode", ctx->app_name);
            return -1;
        }

        // Inspect IREP structure (no script buffer for bytecode)
        inspect_irep(ctx->mrb, ctx->app_name, irep_obj, NULL, NULL);
    } else if (load_mode == FMRB_LOAD_MODE_FILE) {
        // Load from Ruby source file
        const char* filepath = (const char*)load_data;
        size_t script_size = 0;

        FMRB_LOGI(TAG, "[%s] Loading Ruby script from file: %s", ctx->app_name, filepath);

        script_buffer = load_script_file(filepath, &script_size);
        if (!script_buffer) {
            FMRB_LOGE(TAG, "[%s] Failed to load script file: %s", ctx->app_name, filepath);
            return -1;
        }
        need_free_script = true;

        mrc_ccontext *cc = mrc_ccontext_new(ctx->mrb);
        if (!cc) {
            FMRB_LOGE(TAG, "[%s] Failed to create compile context", ctx->app_name);
            fmrb_sys_free(script_buffer);
            return -1;
        }

        // Set the source filename so the prism codegen emits debug_info
        // (filename and line numbers). Without a filename, codegen skips
        // debug_info and the remote debugger cannot map pc -> file:line for
        // on-device compiled apps. ctx->filepath is the script's path, or a
        // built-in app's builtin_path.
        if (ctx->filepath[0] != '\0') {
            mrc_ccontext_filename(cc, ctx->filepath);
        }
#ifdef FMRB_HAVE_CHECKPOINT
        fmrb_app_checkpoint_add_source(ctx, script_buffer, script_size);
#endif
        // The file as written goes to the checkpoint (shown, not run); the
        // start call goes after it (load_script_file left room for it).
        memcpy(script_buffer + script_size, AUTOSTART_CALL, sizeof(AUTOSTART_CALL));
        script_size += sizeof(AUTOSTART_CALL) - 1;

        const uint8_t *script_ptr = (const uint8_t *)script_buffer;
        FMRB_LOGI(TAG, "[%s] Script size: %zu bytes", ctx->app_name, script_size);
        FMRB_LOGI(TAG, "[%s] script_buffer range: %p - %p",
                  ctx->app_name, (void*)script_buffer, (void*)((uint8_t*)script_buffer + script_size));

        // The compiler allocates from this app's pool and raises NoMemoryError
        // when it runs out (a script in the 500 KB pool hits that around
        // 12-25 KB of source, compile peak being many times the text). With no
        // jump buffer armed, that raise was an abort() -- the whole OS died,
        // and on the device that is a reboot, for the crime of opening one
        // app. Catch it here and fail the spawn like any other compile error.
        {
            struct mrb_jmpbuf compile_jmp;
            struct mrb_jmpbuf *prev_jmp = ctx->mrb->jmp;
            MRB_TRY(&compile_jmp) {
                ctx->mrb->jmp = &compile_jmp;
                irep_obj = mrc_load_string_cxt(cc, &script_ptr, script_size);
                // The irep's symbol tables still hold prism constant ids,
                // whose name bytes live in cc's two arenas (the parse tree's
                // and the parser's own). Interning them into the VM
                // (mrb_intern copies each name, the debug info's file names
                // included) is what lets cc go below; it allocates, so it
                // runs under the same catch.
                if (irep_obj) {
                    mrc_resolve_intern(cc, irep_obj);
                }
                ctx->mrb->jmp = prev_jmp;
            } MRB_CATCH(&compile_jmp) {
                ctx->mrb->jmp = prev_jmp;
                irep_obj = NULL;
            } MRB_END_EXC(&compile_jmp);
        }

        FMRB_LOGI(TAG, "[%s] After mrc_load_string_cxt, irep_obj=%p, mrb->exc=%p",
                  ctx->app_name, irep_obj, ctx->mrb->exc);

        if (!irep_obj) {
            FMRB_LOGE(TAG, "[%s] Failed to compile Ruby script", ctx->app_name);
            if (ctx->mrb->exc == (struct RObject *)ctx->mrb->nomem_err) {
                // Out of pool while compiling: say what to do about it, not
                // just what happened.
                log_pool_usage(ctx, "at compile failure", true);
                set_last_error(ctx,
                    "Out of memory while compiling.\n"
                    "Set large_memory = 1 in the app's .toml.", NULL);
                FMRB_LOGE(TAG, "[%s] %s", ctx->app_name, s_last_error_msg);
                notify_error_to_kernel(ctx);
            } else if (ctx->mrb->exc) {
                mrb_value exc_str = mrb_exc_get_output(ctx->mrb, (struct RObject *)ctx->mrb->exc);
                set_last_error(ctx, RSTRING_PTR(exc_str), ctx->mrb);
                FMRB_LOGE(TAG, "[%s] %s", ctx->app_name, s_last_error_msg);
                notify_error_to_kernel(ctx);
                mrb_print_error(ctx->mrb);
            } else {
                set_last_error(ctx, "Compile error (unknown)", NULL);
                notify_error_to_kernel(ctx);
            }
            // After a longjmp out of a half-finished compile, cc's innards are
            // in an unknown state; freeing it could be a second crash. Its
            // memory came from this app's pool, which is torn down with the
            // failed spawn anyway, so it is left to that.
            if (ctx->mrb->exc != (struct RObject *)ctx->mrb->nomem_err) {
                mrc_ccontext_free(cc);
            }
            fmrb_sys_free(script_buffer);
            return -1;
        }

        FMRB_LOGI(TAG, "[%s] Ruby script compiled successfully", ctx->app_name);

        // With its symbols interned, the irep no longer points into cc: its
        // iseq, pool strings, child ireps and debug info were allocated on
        // their own (mrc_malloc). So cc, parse tree included (Prism 2 keeps
        // the tree until the context goes, 4-10 times the source), is given
        // back before the app runs, as picoruby-eval does for every eval.
        // Nothing interns between here and mrb_proc_new below, so the symbol
        // GC cannot take the names before the proc holds them.
        mrc_ccontext_free(cc);
        log_pool_usage(ctx, "after compile", false);

        // Inspect IREP structure (with script buffer range for analysis)
        inspect_irep(ctx->mrb, ctx->app_name, irep_obj,
                    script_buffer, (uint8_t*)script_buffer + script_size);

        // script_buffer cannot be freed here.
        // TODO: investigate how the buffer is used.
    } else {
        FMRB_LOGE(TAG, "[%s] Invalid load mode: %d", ctx->app_name, load_mode);
        return -1;
    }

    // Execute irep
    FMRB_LOGD(TAG, "[%s] Execute irep", ctx->app_name);

    // mrc_create_task without its mrc_resolve_intern: done above for a
    // compiled script, and an irep from mrb_read_irep has VM symbols already.
    mrb_value name = mrb_str_new_cstr(ctx->mrb, ctx->app_name);
    struct RProc *proc = mrb_proc_new(ctx->mrb, (const mrb_irep *)irep_obj);
    proc->c = NULL;
    mrb_value task = mrb_create_task(ctx->mrb, proc, name, mrb_nil_value(), mrb_obj_value(ctx->mrb->top_self));
    if (mrb_nil_p(task)) {
        FMRB_LOGE(TAG, "[%s] mrb_create_task failed, mrb->exc=%p", ctx->app_name, ctx->mrb->exc);
        if (need_free_script) {
            fmrb_sys_free(script_buffer);
        }
        return -1;
    }

    // Told apart from the Tasks the program makes (mrb_task_ended_by_exception).
    ctx->mruby_program_task = mrb_obj_ptr(task);

#ifdef FMRB_HAVE_CHECKPOINT
    // A restored image finds the program's Task again by this (doc/checkpoint).
    fmrb_app_checkpoint_host_task(ctx, task);
#endif

    FMRB_LOGD(TAG, "[%s] mrb_task_run - BEFORE execution", ctx->app_name);
    mrb_task_run(ctx->mrb);
    FMRB_LOGD(TAG, "[%s] mrb_task_run - AFTER execution, mrb->exc=%p", ctx->app_name, ctx->mrb->exc);

    if (!report_mruby_result(ctx, task)) {
        report_autostart_refusal(ctx, task);
    }

    mrb_vm_ci_env_clear(ctx->mrb, ctx->mrb->c->cibase);
    // irep_obj is not freed here. The proc above holds it (mrb_proc_new
    // takes a reference), and the upstream callers of the same
    // path (r2p2, picoruby) leave it to the VM as well. mrc_irep_free also
    // only understands the compiler's own layout: an irep from mrb_read_irep
    // (built-in apps) keeps pool, syms and reps inside one block, so freeing
    // them released addresses that were never allocations. mrb_close in
    // destroy_vm frees it with the rest of the VM.

    // Return script buffer to caller for later cleanup
    *script_buffer_out = script_buffer;
    *need_free_out = need_free_script;

    return 0;
}

/**
 * Lua debug hook: count-based. A Lua app runs on the app shell, which reads
 * a stop between the app's calls; this only unwinds a call that has run for
 * too long (fmrb_app_shell_unwind_now) by raising a Lua error, so the call
 * returns and the shell ends the app.
 */
static void lua_exit_check_hook(lua_State* L, lua_Debug* ar) {
    (void)ar;
    fmrb_app_task_context_t* ctx = fmrb_current();
    if (!ctx) return;
    if (fmrb_app_shell_unwind_now(ctx)) {
        FMRB_LOGI(TAG, "[%s] Lua close requested, unwinding VM", ctx->app_name);
        lua_pushliteral(L, "__fmrb_close_requested__");
        lua_error(L);  // longjmp out of pcall; does not return
    }
}

/**
 * Execute Lua script
 * @return 0 on success, -1 on error
 */
static int execute_lua_script(fmrb_app_task_context_t* ctx,
                              fmrb_load_mode_t load_mode,
                              void* load_data) {
    char* script_buffer = NULL;

    if (load_mode == FMRB_LOAD_MODE_BYTECODE) {
        // Load from Lua bytecode chunk
        FMRB_LOGW(TAG, "[%s] Lua bytecode loading not yet implemented", ctx->app_name);
        return -1;
    } else if (load_mode == FMRB_LOAD_MODE_FILE) {
        // Load from Lua source file
        const char* filepath = (const char*)load_data;
        size_t script_size = 0;

        FMRB_LOGI(TAG, "[%s] Loading Lua script from file: %s", ctx->app_name, filepath);

        script_buffer = load_script_file(filepath, &script_size);
        if (!script_buffer) {
            FMRB_LOGE(TAG, "[%s] Failed to load script file: %s", ctx->app_name, filepath);
            return -1;
        }

        // Load and compile Lua script
        int load_result = luaL_loadbuffer(ctx->lua, script_buffer, script_size, filepath);
        if (load_result != LUA_OK) {
            const char* err_msg = lua_tostring(ctx->lua, -1);
            FMRB_LOGE(TAG, "[%s] Failed to compile Lua script: %s",
                      ctx->app_name, err_msg ? err_msg : "unknown error");
            lua_pop(ctx->lua, 1);  // Pop error message
            fmrb_sys_free(script_buffer);
            return -1;
        }

        FMRB_LOGI(TAG, "[%s] Lua script compiled successfully", ctx->app_name);

        // Free script buffer immediately after compilation (no longer needed)
        fmrb_sys_free(script_buffer);
        script_buffer = NULL;

        // Install exit-signal hook: fires every N VM instructions so the
        // kernel can end a call that does not return.
        lua_sethook(ctx->lua, lua_exit_check_hook, LUA_MASKCOUNT, 100);

        // Run it on the app shell: the top level, then the functions it
        // exports (doc/app_boundary W3).
        char err[512];   // on the app task stack (16 KB)
        if (fmrb_lua_shell_run(ctx, ctx->lua, err, sizeof(err)) != FMRB_OK) {
            FMRB_LOGE(TAG, "[%s] Lua app error: %s", ctx->app_name,
                      err[0] ? err : "unknown error");
            // The same error window a Ruby app's exception gets.
            set_last_error(ctx, err[0] ? err : "Lua app error", NULL);
            notify_error_to_kernel(ctx);
            return -1;
        }
        FMRB_LOGI(TAG, "[%s] Lua app ended", ctx->app_name);
    }

    return 0;
}

/**
 * Execute MicroPython script
 *
 * The stop path is a VM hook rather than a debug hook (see fmrb_mp.c); by the
 * time this returns, a requested stop has already unwound the VM.
 *
 * @return 0 on success, -1 on error
 */
static int execute_micropython_script(fmrb_app_task_context_t* ctx,
                                      fmrb_load_mode_t load_mode,
                                      void* load_data) {
    if (load_mode != FMRB_LOAD_MODE_FILE) {
        // .mpy loading would need MICROPY_PERSISTENT_CODE_LOAD and a compiler
        // on the host side; apps ship as source for now.
        FMRB_LOGW(TAG, "[%s] MicroPython bytecode loading not supported", ctx->app_name);
        return -1;
    }

    const char* filepath = (const char*)load_data;
    size_t script_size = 0;

    FMRB_LOGI(TAG, "[%s] Loading Python script from file: %s", ctx->app_name, filepath);

    char* script_buffer = load_script_file(filepath, &script_size);
    if (!script_buffer) {
        FMRB_LOGE(TAG, "[%s] Failed to load script file: %s", ctx->app_name, filepath);
        return -1;
    }

    fmrb_err_t ret = fmrb_mp_exec(ctx, script_buffer, script_size, filepath);
    fmrb_sys_free(script_buffer);

    if (ret != FMRB_OK) {
        // fmrb_mp_exec has already logged the traceback.
        return -1;
    }

    FMRB_LOGI(TAG, "[%s] Python script executed successfully", ctx->app_name);
    return 0;
}

/**
 * Execute BASIC script
 * @return 0 on success, -1 on error
 */
static int execute_basic_script(fmrb_app_task_context_t* ctx,
                                fmrb_load_mode_t load_mode,
                                void* load_data) {
    char* script_buffer = NULL;

    if (load_mode == FMRB_LOAD_MODE_BYTECODE) {
        // BASIC doesn't support bytecode yet
        FMRB_LOGW(TAG, "[%s] BASIC bytecode loading not supported", ctx->app_name);
        return -1;
    } else if (load_mode == FMRB_LOAD_MODE_FILE) {
        // Load from BASIC source file
        const char* filepath = (const char*)load_data;
        size_t script_size = 0;

        FMRB_LOGI(TAG, "[%s] Loading BASIC script from file: %s", ctx->app_name, filepath);

        script_buffer = load_script_file(filepath, &script_size);
        if (!script_buffer) {
            FMRB_LOGE(TAG, "[%s] Failed to load script file: %s", ctx->app_name, filepath);
            return -1;
        }

        // Load BASIC program
        fmrb_err_t load_result = fmrb_basic_load(ctx->basic, script_buffer);
        if (load_result != FMRB_OK) {
            FMRB_LOGE(TAG, "[%s] Failed to load BASIC program", ctx->app_name);
            fmrb_sys_free(script_buffer);
            return -1;
        }

        FMRB_LOGI(TAG, "[%s] BASIC program loaded successfully", ctx->app_name);

        // Free script buffer immediately after loading (no longer needed)
        fmrb_sys_free(script_buffer);
        script_buffer = NULL;

        // Initialize console window for PRINT output (if not headless)
        basic_console_ctx_t* console = NULL;
        if (!ctx->headless) {
            console = (basic_console_ctx_t*)fmrb_malloc(ctx->mem_handle,
                                                         sizeof(basic_console_ctx_t));
            if (console) {
                memset(console, 0, sizeof(basic_console_ctx_t));
                if (basic_console_init(console, ctx) == FMRB_OK) {
                    // The 28x24 text screen is the output device; PRINT text
                    // still reaches the log through the adapter.
                    basic_screen_ops_t screen_ops = {
                        .cell = basic_console_draw_cell,
                        .present = basic_console_present,
                        .fill = basic_console_fill,
                        .palette = basic_console_set_palette,
                        .charset = basic_console_set_charset,
                        .filter = basic_console_set_filter,
                        .sprite_palette = basic_console_set_sprite_palette,
                        .user_data = console
                    };
                    fmrb_basic_set_screen_ops(ctx->basic, &screen_ops);
                    basic_sprite_ops_t sprite_ops = {
                        .update = basic_console_sprite_update,
                        .plane = basic_console_sprite_plane,
                        .user_data = console
                    };
                    fmrb_basic_set_sprite_ops(ctx->basic, &sprite_ops);
                    basic_console_register_gfx_ops(ctx->basic, console);
                } else {
                    fmrb_free(ctx->mem_handle, console);
                    console = NULL;
                }
            } else {
                FMRB_LOGW(TAG, "[%s] Failed to allocate console context", ctx->app_name);
            }
        }

        // Execute BASIC program
        fmrb_err_t exec_result = fmrb_basic_run(ctx->basic);
        if (exec_result != FMRB_OK) {
            FMRB_LOGE(TAG, "[%s] BASIC execution error", ctx->app_name);
        } else {
            FMRB_LOGI(TAG, "[%s] BASIC program executed successfully", ctx->app_name);
        }

        // Cleanup console
        if (console) {
            basic_console_destroy(console);
            fmrb_free(ctx->mem_handle, console);
        }

        if (exec_result != FMRB_OK) {
            return -1;
        }
    }

    return 0;
}

/**
 * Execute native C function
 * @return 0 on success, -1 on error
 */
static int execute_native_function(fmrb_app_task_context_t* ctx, void* load_data) {
    void (*native_func)(void*) = (void (*)(void*))load_data;
    if (native_func) {
        FMRB_LOGI(TAG, "[%s] Executing native function", ctx->app_name);
        native_func(ctx);
        return 0;
    } else {
        FMRB_LOGE(TAG, "[%s] Native function pointer is NULL", ctx->app_name);
        return -1;
    }
}

/**
 * Destroy VM and cleanup resources
 *
 * forced: the app's task was deleted by fmrb_app_kill, possibly in the middle
 * of any C call, and this runs in the killer's task.
 */
static void destroy_vm(fmrb_app_task_context_t* ctx, bool forced) {
    switch (ctx->vm_type) {
        case FMRB_VM_TYPE_MRUBY:
            if (ctx->mrb) {
                FMRB_LOGI(TAG, "[%s] Closing mruby VM", ctx->app_name);
#ifdef FMRB_HAVE_CHECKPOINT
                fmrb_app_checkpoint_vm_closing(ctx);
#endif
                // Cleanup VM resources (unregister from HAL tick manager)
                fmrb_app_vm_cleanup(ctx->mrb);
                if (forced) {
                    // mrb_close runs every object's free function and every
                    // gem's final hook (a File's close among them) in the
                    // killer's task, on a VM whose task was deleted in the
                    // middle of any C call -- possibly holding a lock or
                    // halfway through changing the very structures the close
                    // walks. Everything the VM holds lives in the app's
                    // memory pool, which the caller destroys, so dropping it
                    // is enough; the same reasoning as lua_close below. And
                    // mruby frees through the calling task's heap
                    // (mrb_basic_alloc_func reads the current task's est):
                    // from the killer's task every free would land in the
                    // killer's own pool.
                    FMRB_LOGI(TAG, "[%s] Dropping mruby VM (forced kill)", ctx->app_name);
                } else {
                    // The compile context is not here: execute_mruby_script
                    // gives it back as soon as the script is compiled.
                    uint32_t t0 = fmrb_hal_time_get_ms();
                    mrb_close(ctx->mrb);
                    FMRB_LOGI(TAG, "[%s] mruby VM closed in %u ms", ctx->app_name,
                              (unsigned)(fmrb_hal_time_get_ms() - t0));
                }
                ctx->mrb = NULL;
            }
            break;
        case FMRB_VM_TYPE_LUA:
            if (ctx->lua) {
                if (forced) {
                    // lua_close runs every __gc: a file's __gc is fclose, on
                    // a stream whose lock the deleted task may still hold
                    // (it can be killed inside f:write) and whose file the
                    // kill has already closed, and a script's own __gc is
                    // Lua code running in the killer's task. The Lua heap
                    // lives in the app's memory pool, which the caller
                    // destroys, so there is nothing else to free.
                    FMRB_LOGI(TAG, "[%s] Dropping Lua VM (forced kill)", ctx->app_name);
                } else {
                    FMRB_LOGI(TAG, "[%s] Closing Lua VM", ctx->app_name);
                    fmrb_lua_close(ctx->lua);
                }
                ctx->lua = NULL;
            }
            break;
        case FMRB_VM_TYPE_BASIC:
            if (ctx->basic) {
                FMRB_LOGI(TAG, "[%s] Closing BASIC VM", ctx->app_name);
                fmrb_basic_close(ctx->basic);
                ctx->basic = NULL;
            }
            break;
        case FMRB_VM_TYPE_MICROPYTHON:
            if (ctx->mp_active) {
                FMRB_LOGI(TAG, "[%s] Closing MicroPython VM", ctx->app_name);
                fmrb_mp_close(ctx);
                ctx->mp_active = false;
            }
            break;
        case FMRB_VM_TYPE_NATIVE:
            // No VM to close for native functions. A Spinel program gives its
            // claim back when its instance ends (fmrb_app_run_spinel_vm); a
            // forced kill never gets there, so the claim is dropped here or
            // the program could never be started again. The program's
            // file-scope statics stay as the killed instance left them; the
            // next instance resets its own part of them on entry.
            ctx->spinel_program = NULL;
            break;
        case FMRB_VM_TYPE_WASM:
            // fmrb_wasm_app_run has already freed the module and the instance;
            // the pool handle goes below with the others. A forced kill never
            // got there: give its use of the runtime back, or the runtime and
            // its shared pool would never end (and its count never fall).
#ifdef FMRB_HAVE_WASM
            if (forced) {
                fmrb_wasm_app_forget(ctx);
            }
#endif
            break;
        default:
            FMRB_LOGW(TAG, "[%s] Unknown VM type: %d", ctx->app_name, ctx->vm_type);
            break;
    }
    // The est handle points INTO this app's mempool and dies with the VM. It
    // was never cleared here, so after a slot was reused by a non-estalloc VM
    // (BASIC/Lua/MicroPython re-initialize the same pool region as TLSF), the
    // periodic stats dump followed the stale pointer into actively-churned
    // memory and eventually jumped through corrupted bytes (S3 crash,
    // 2026-08-02: InstructionFetchError with the est argument pointing at a
    // BASIC app's pool). A plain aligned store, deliberately not locked here:
    // the normal exit path calls destroy_vm with g_ctx_lock already held, the
    // forced path runs single-writer after the task is deleted, and the stats
    // readers take g_ctx_lock, so they observe NULL or a still-valid handle.
    ctx->est = NULL;
    // The app no longer counts against single_instance / exclusive_group:
    // both exit paths come through here, and the slot may take a while longer
    // to be reaped.
    ctx->launch_claimed = false;
}

/**
 * Give back the Spinel gem instances (raycast, fft, spinel_hello) an ending
 * app still owns, so the next app can have them (doc/spinel_multi_instance,
 * G1). Runs after the VM is gone, on both exit paths; on the forced one it is
 * the only release, since the dropped VM ran no gem's final hook.
 */
static void release_spinel_gems(fmrb_app_task_context_t* ctx, fmrb_task_handle_t task) {
    const int dropped = fmrb_spinel_gem_task_ended((void*)task);
    if (dropped) {
        FMRB_LOGI(TAG, "[%s gen=%u] Released %d Spinel gem instance(s) it still owned",
                  ctx->app_name, ctx->gen, dropped);
    }
}

/**
 * Close the files and directories an ending app still has open.
 *
 * Runs in the app's own cleanup; the forced path does the same inline because
 * it has to stay under the lock it already holds.
 */
static void close_owned_files(fmrb_app_task_context_t* ctx, fmrb_task_handle_t task) {
    fmrb_hal_file_lock(UINT32_MAX);
    const size_t closed = fmrb_hal_file_close_owned_locked(task);
    fmrb_hal_file_unlock();
    // The next app in this slot starts at "/" (doc/api_fixes F7).
    fmrb_hal_file_cwd_forget(ctx->app_id);
    if (closed) {
        FMRB_LOGW(TAG, "[%s gen=%u] Closed %u file(s) left open",
                  ctx->app_name, ctx->gen, (unsigned)closed);
    }
}

/**
 * Refuse a launch its .app.toml rules out (doc/spinel_multi_instance, G2).
 *
 * single_instance: no second app from the same file. exclusive_group: no two
 * apps of the same group at once, whichever came first (the apps that share
 * the Spinel FFT instance and the C FFT work buffers declare "fft"). Only apps
 * that passed this check count, and they stop counting when their VM goes
 * (destroy_vm), so an app without either key is never refused here and never
 * refuses another. Decided under g_ctx_lock, so two launches at once cannot
 * both pass. The refusal goes to the error dialog like a second Python app.
 */
static fmrb_err_t launch_claim(fmrb_app_task_context_t* ctx) {
    const bool grouped = ctx->exclusive_group[0] != '\0';
    if (!ctx->single_instance && !grouped) {
        return FMRB_OK;
    }
    const fmrb_app_task_context_t* same_file = NULL;
    const fmrb_app_task_context_t* same_group = NULL;
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    for (int32_t i = 0; i < FMRB_MAX_APPS; i++) {
        const fmrb_app_task_context_t* other = &g_ctx_pool[i];
        if (other == ctx || other->state == PROC_STATE_FREE || !other->launch_claimed) {
            continue;
        }
        if (ctx->single_instance && ctx->filepath[0] != '\0' &&
            strcmp(other->filepath, ctx->filepath) == 0) {
            same_file = other;
            break;
        }
        if (grouped && strcmp(other->exclusive_group, ctx->exclusive_group) == 0) {
            same_group = other;
        }
    }
    if (!same_file && !same_group) {
        ctx->launch_claimed = true;
    }
    fmrb_semaphore_give(g_ctx_lock);

    if (same_file) {
        FMRB_LOGE(TAG, "[%s] Already running as pid %d; single_instance",
                  ctx->app_name, (int)same_file->app_id);
        set_last_error(ctx,
                       "This app is already running.\n"
                       "Only one copy of it can run at a time.", NULL);
        notify_error_to_kernel(ctx);
        return FMRB_ERR_BUSY;
    }
    if (same_group) {
        FMRB_LOGE(TAG, "[%s] %s (pid %d) is running; exclusive_group \"%s\"",
                  ctx->app_name, same_group->app_name, (int)same_group->app_id,
                  ctx->exclusive_group);
        char msg[128];
        fmrb_snprintf(msg, sizeof(msg),
                 "%s is already running.\n"
                 "Only one \"%s\" app can run at a time.",
                 same_group->app_name, ctx->exclusive_group);
        set_last_error(ctx, msg, NULL);
        notify_error_to_kernel(ctx);
        return FMRB_ERR_BUSY;
    }
    return FMRB_OK;
}

/**
 * Application task entry point
 */
static void app_task_main(void* arg) {
    fmrb_app_task_context_t* ctx = (fmrb_app_task_context_t*)arg;
    char* script_buffer = NULL;
    bool need_free_script = false;

    // Reset per-run termination flag (context slots are reused on respawn)
    ctx->should_exit = false;

    // Register in TLS with destructor
    fmrb_task_set_tls_with_del(0, FMRB_APP_TLS_INDEX, ctx, tls_destructor);

    FMRB_LOGI(TAG, "[%s gen=%u] Task started (core=%d, prio=%u)",
             ctx->app_name, ctx->gen, fmrb_get_core_id(), fmrb_task_get_priority(0));

    // .app.toml single_instance / exclusive_group: refused before any VM
    // exists, so a refused app costs nothing but its slot for a moment.
    if (launch_claim(ctx) != FMRB_OK) {
        goto cleanup;
    }

    // Create VM based on vm_type
    switch (ctx->vm_type) {
        case FMRB_VM_TYPE_MRUBY:
            if (create_vm_mruby(ctx) != 0) {
                goto cleanup;
            }
            break;
        case FMRB_VM_TYPE_LUA:
            if (create_vm_lua(ctx) != 0) {
                goto cleanup;
            }
            break;
        case FMRB_VM_TYPE_BASIC:
            FMRB_LOGI(TAG, "[%s] Creating BASIC VM", ctx->app_name);
            ctx->basic = fmrb_basic_newstate(ctx);
            if (!ctx->basic) {
                FMRB_LOGE(TAG, "[%s] Failed to create BASIC state", ctx->app_name);
                goto cleanup;
            }
            break;
        case FMRB_VM_TYPE_MICROPYTHON:
            if (create_vm_micropython(ctx) != 0) {
                goto cleanup;
            }
            break;
#ifdef FMRB_HAVE_WASM
        case FMRB_VM_TYPE_WASM:
            // The module and its instance are made in fmrb_wasm_app_run, in
            // the app's pool and the runtime's; nothing to make before it.
            FMRB_LOGI(TAG, "[%s] wasm app (mempool=%d)", ctx->app_name, ctx->mempool_id);
            break;
#endif
        case FMRB_VM_TYPE_NATIVE:
            FMRB_LOGI(TAG, "[%s] Native function mode", ctx->app_name);
            break;
        default:
            FMRB_LOGE(TAG, "[%s] Unknown VM type: %d", ctx->app_name, ctx->vm_type);
            goto cleanup;
    }

    // Create the message queue before the state transitions to RUNNING so
    // any sender that observes RUNNING is guaranteed to find a registered
    // queue. Otherwise messages sent during the window between RUNNING and
    // the mruby task's _init binding are silently dropped (FMRB_ERR_NOT_FOUND).
    {
        uint32_t queue_len = (ctx->type == APP_TYPE_KERNEL)
                             ? FMRB_KERNEL_MSG_QUEUE_LEN
                             : FMRB_USER_APP_MSG_QUEUE_LEN;
        fmrb_msg_queue_config_t queue_config = {
            .queue_length = queue_len,
            .message_size = sizeof(fmrb_msg_t)
        };
        fmrb_err_t qret = fmrb_msg_create_queue(ctx->app_id, &queue_config);
        if (qret != FMRB_OK) {
            FMRB_LOGE(TAG, "[%s] Failed to create message queue: %d",
                      ctx->app_name, qret);
            goto cleanup;
        }
    }

    // Transition to RUNNING
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    if (!transition_state(ctx, PROC_STATE_RUNNING)) {
        fmrb_semaphore_give(g_ctx_lock);
        FMRB_LOGE(TAG, "[%s] Failed to transition to RUNNING", ctx->app_name);
        goto cleanup;
    }
    fmrb_semaphore_give(g_ctx_lock);

    // Get load mode and data from context
    fmrb_load_mode_t load_mode = ctx->load_mode;
    void* load_data = ctx->load_data;

    // Execute based on VM type
    switch (ctx->vm_type) {
        case FMRB_VM_TYPE_MRUBY:
#ifdef FMRB_HAVE_CHECKPOINT
            if (load_mode == FMRB_LOAD_MODE_CHECKPOINT) {
                (void)execute_mruby_checkpoint(ctx);  // errors are reported inside
                break;
            }
#endif
            if (execute_mruby_script(ctx, load_mode, load_data, &script_buffer, &need_free_script) != 0) {
                // Error already logged in execute_mruby_script
            }
            break;

        case FMRB_VM_TYPE_LUA:
            if (execute_lua_script(ctx, load_mode, load_data) != 0) {
                // Error already logged in execute_lua_script
            }
            break;

        case FMRB_VM_TYPE_BASIC:
            if (execute_basic_script(ctx, load_mode, load_data) != 0) {
                // Error already logged in execute_basic_script
            }
            break;

        case FMRB_VM_TYPE_MICROPYTHON:
            if (execute_micropython_script(ctx, load_mode, load_data) != 0) {
                // Error already logged in execute_micropython_script
            }
            break;
#ifdef FMRB_HAVE_WASM
        case FMRB_VM_TYPE_WASM:
            if (load_mode != FMRB_LOAD_MODE_FILE) {
                FMRB_LOGE(TAG, "[%s] a wasm app loads from a file only", ctx->app_name);
                break;
            } else {
                char err[256];   // on the app task stack
                if (fmrb_wasm_app_run(ctx, (const char *)load_data, err, sizeof(err)) != FMRB_OK) {
                    // The same error window a Ruby app's exception gets.
                    set_last_error(ctx, err[0] ? err : "wasm app error", NULL);
                    notify_error_to_kernel(ctx);
                } else {
                    FMRB_LOGI(TAG, "[%s] wasm app ended", ctx->app_name);
                }
            }
            break;
#endif

        case FMRB_VM_TYPE_NATIVE:
            if (execute_native_function(ctx, load_data) != 0) {
                // Error already logged in execute_native_function
            }
            break;

        default:
            FMRB_LOGE(TAG, "[%s] Unknown VM type: %d", ctx->app_name, ctx->vm_type);
            break;
    }

cleanup:
    FMRB_LOGI(TAG, "[%s gen=%u] Task exiting normally", ctx->app_name, ctx->gen);

    // Perform cleanup immediately before task deletion
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);

    // Move to STOPPING so the kernel reaper sees a consistent state.
    // INIT (setup failed before RUNNING) is also reapable.
    if (ctx->state == PROC_STATE_RUNNING || ctx->state == PROC_STATE_SUSPENDED) {
        transition_state(ctx, PROC_STATE_STOPPING);
    }
    // INIT remains INIT here — fmrb_app_reap() accepts INIT or STOPPING.

    // Close VM based on type (BEFORE destroying memory handle!)
    destroy_vm(ctx, false);

    // A Spinel gem instance this app still owns. mrb_close normally ended it
    // through the gem's final hook; this is the net for whatever did not.
    release_spinel_gems(ctx, fmrb_task_get_current());

    // Files the app left open: an exit request unwinds a VM without running
    // the script's close (and mruby never finalizes File objects here), which
    // would keep the handle slot and the filesystem's open-file state for good.
    close_owned_files(ctx, fmrb_task_get_current());

    // Anything the binding's cleanup already released is a no-op here; this is
    // the net for the paths that skip it, such as an uncaught exception.
    fmrb_app_canvas_release_all(ctx);

    // Delete message queue
    fmrb_msg_delete_queue(ctx->app_id);

    // The app's UARTs (every target: the sim has a stand-in for them).
    fmrb_uart_release_owner((void *)fmrb_task_get_current());
#if !defined(FMRB_PLATFORM_HOSTED)
    // The serial MIDI output, when this app was the last that had asked for
    // it: its UART and pin go back (after the VM, whose MIDI gem ended the
    // app's notes on its way out).
    fmrb_midi_serial_release_owner((void *)fmrb_task_get_current(), (uint8_t)ctx->app_id);
#endif
#ifndef CONFIG_IDF_TARGET_LINUX
    // Release HW resources (I2C, RMT, GPIO pins)
    hw_proxy_release_resources((hw_proxy_task_handle_t)fmrb_task_get_current());
#endif

    // Free script buffer AFTER VM is closed (IRep may reference this buffer)
    if (need_free_script && script_buffer) {
        fmrb_sys_free(script_buffer);
    }

    // Destroy memory handle AFTER VM is closed
    if (ctx->mem_handle >= 0) {
        fmrb_mem_destroy_handle(ctx->mem_handle);
        ctx->mem_handle = -1;
    }

    // Delete semaphore
    if (ctx->semaphore) {
        fmrb_semaphore_delete(ctx->semaphore);
        ctx->semaphore = NULL;
    }

    // Slot stays in STOPPING; the kernel reaper transitions to FREE after
    // deleting this task externally (see fmrb_app_reap).
    fmrb_semaphore_give(g_ctx_lock);

    FMRB_LOGI(TAG, "[%s gen=%u] Resources cleaned up", ctx->app_name, ctx->gen);

    // Notify kernel of app termination AFTER all resources are released.
    // Kernel will call fmrb_app_reap() which deletes this task externally —
    // self-delete on SMP races with the TLS destructor and IDLE-task TCB
    // reclaim, leaving stale entries in the task monitor table.
    {
        fmrb_msg_t exit_msg = {
            .type = FMRB_MSG_TYPE_APP_CONTROL,
            .src_pid = ctx->app_id,
        };
        uint8_t *d = exit_msg.data;
        size_t p = 0;
        // "expected" travels in the message rather than being read off the
        // context afterwards: a kill can reap the slot before the kernel gets
        // to this notification, and then there is nothing left to ask.
        d[p++] = 0x82;  // fixmap 2
        d[p++] = 0xA3; memcpy(&d[p], "cmd", 3); p += 3;
        d[p++] = 0xA4; memcpy(&d[p], "exit", 4); p += 4;
        d[p++] = 0xA8; memcpy(&d[p], "expected", 8); p += 8;
        d[p++] = ctx->expected_stop ? 0xC3 : 0xC2;
        exit_msg.size = p;
        fmrb_msg_send(PROC_ID_KERNEL, &exit_msg, 100);
    }

    // Park until the kernel reaps this task. fmrb_task_delete() called from
    // the kernel context wakes us up by deleting the TCB. Nothing below this
    // store may take a lock: the reapers delete the task as soon as they see
    // it (fmrb_app_reap, fmrb_app_kill).
    ctx->parked = true;
    while (1) {
        fmrb_task_delay(FMRB_MS_TO_TICKS(10000));
    }
}

#if defined(CONFIG_IDF_TARGET_LINUX) && !defined(FMRB_RTOS_COOPERATIVE)
extern void dump_signal_mask(const char*);
extern void log_itimer_real(const char*);
#endif

static void app_task_test(void* arg) {
    FMRB_LOGI("SIG", "[app_task_test] enter");
#if defined(CONFIG_IDF_TARGET_LINUX) && !defined(FMRB_RTOS_COOPERATIVE)
    dump_signal_mask("app_task_test");
    log_itimer_real("app_task_test");
#endif
    while (1) {
        FMRB_LOGI("SIG", "testapp  tick=%u", (unsigned)fmrb_task_get_tick_count());
        fmrb_task_delay(FMRB_MS_TO_TICKS(1000));
    }
}



// ============================================================================
// Public APIs
// ============================================================================

/**
 * Initialize app context management (call once at boot)
 */
// Provided by the rake-built libmruby (picoruby-mruby/src/alloc.c). Used by
// the boot-time ABI guard below.
extern size_t picorb_abi_mrb_state_size(void);

/*
 * The calling task's slot for the file HAL's working directory
 * (fmrb_hal_file_set_cwd_slot): an app's id, or -1 for the kernel, the host
 * and any task that is not an app, which stay at "/".
 */
static int cwd_slot_of_current(void) {
    fmrb_app_task_context_t* ctx = fmrb_current();
    if (ctx == NULL || ctx->app_id == PROC_ID_KERNEL || ctx->app_id == PROC_ID_HOST) {
        return -1;
    }
    return (int)ctx->app_id;
}

fmrb_semaphore_t fmrb_app_mutex_once(fmrb_semaphore_t* slot) {
    if (*slot != NULL || g_ctx_lock == NULL) {
        return *slot;
    }
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    if (*slot == NULL) {
        *slot = fmrb_semaphore_create_mutex();
    }
    fmrb_semaphore_give(g_ctx_lock);
    return *slot;
}

bool fmrb_app_init(void) {
    if (g_ctx_lock != NULL) {
        FMRB_LOGW(TAG, "App context already initialized");
        return false;
    }

    // ABI guard: rake-built libmruby and this CMake-built TU must agree on
    // every layout-affecting MRB_* define (mruby_abi_defines.cmake). On
    // mismatch, struct offsets shift and the VM corrupts at runtime, so fail
    // loudly here instead.
    if (picorb_abi_mrb_state_size() != sizeof(mrb_state)) {
        FMRB_LOGE(TAG, "mruby ABI mismatch: libmruby sizeof(mrb_state)=%u, main=%u. "
                  "Sync mruby_abi_defines.cmake with the rake build defines.",
                  (unsigned)picorb_abi_mrb_state_size(), (unsigned)sizeof(mrb_state));
        abort();
    }

#ifdef FMRB_HAVE_WASM
    fmrb_wasm_init();
#endif

    // Create mutex
    g_ctx_lock = fmrb_semaphore_create_mutex();
    if (!g_ctx_lock) {
        FMRB_LOGE(TAG, "Failed to create mutex");
        return false;
    }

    // The file HAL's per-app working directory asks which app is calling.
    fmrb_hal_file_set_cwd_slot(cwd_slot_of_current);

    // Initialize context pool
    for (int32_t i = 0; i < FMRB_MAX_APPS; i++) {
        memset(&g_ctx_pool[i], 0, sizeof(fmrb_app_task_context_t));
        g_ctx_pool[i].app_id = i;
        g_ctx_pool[i].state = PROC_STATE_FREE;
        g_ctx_pool[i].gen = 0;
    }

    FMRB_LOGI(TAG, "App context management initialized (max_apps=%d)", FMRB_MAX_APPS);
    return true;
}


/**
 * Spawn simple debug task (no context management, no mruby VM)
 */
static fmrb_task_handle_t g_task_debug = 0;
fmrb_err_t fmrb_app_spawn_simple(const fmrb_spawn_attr_t* attr, int32_t* out_id) {
    if (!attr || !attr->name) {
        FMRB_LOGE(TAG, "Invalid spawn attributes");
        return FMRB_ERR_INVALID_PARAM;
    }

    if (!out_id) {
        FMRB_LOGE(TAG, "out_id is NULL");
        return FMRB_ERR_INVALID_PARAM;
    }

    fmrb_base_type_t result = fmrb_task_create(
        app_task_test, attr->name, attr->stack_words,
        NULL, attr->priority, &g_task_debug);


    if (result == FMRB_PASS) {
        *out_id = -1;  // No context ID for simple spawn
        FMRB_LOGI(TAG, "[%s] Debug task spawned (prio=%u)", attr->name, attr->priority);
        return FMRB_OK;
    } else {
        FMRB_LOGE(TAG, "[%s] Failed to create debug task", attr->name);
        return FMRB_ERR_FAILED;
    }
}

/**
 * Spawn new app task
 */
fmrb_err_t fmrb_app_spawn(const fmrb_spawn_attr_t* attr, int32_t* out_id) {
    // What the unwind path reports. Most failures there are "something went
    // wrong late in the spawn"; running out of memory is worth saying as such,
    // because the kernel turns it into what the user is told.
    fmrb_err_t unwind_err = FMRB_ERR_FAILED;

    if (!attr || !attr->name) {
        FMRB_LOGE(TAG, "Invalid spawn attributes");
        return FMRB_ERR_INVALID_PARAM;
    }

    FMRB_LOGI(TAG, "fmrb_app_spawn: name=%s, vm_type=%d, mode=%d, type=%d",
              attr->name, attr->vm_type, attr->load_mode, attr->type);

    // Validate load mode and source based on VM type
    if (attr->vm_type == FMRB_VM_TYPE_NATIVE) {
        if (!attr->native_func) {
            FMRB_LOGE(TAG, "native_func is NULL for NATIVE mode");
            return FMRB_ERR_INVALID_PARAM;
        }
    } else {
        // mruby or Lua - validate bytecode/file
        if (attr->load_mode == FMRB_LOAD_MODE_BYTECODE) {
            if (!attr->bytecode) {
                FMRB_LOGE(TAG, "bytecode is NULL for BYTECODE mode");
                return FMRB_ERR_INVALID_PARAM;
            }
        } else if (attr->load_mode == FMRB_LOAD_MODE_FILE) {
            if (!attr->filepath) {
                FMRB_LOGE(TAG, "filepath is NULL for FILE mode");
                return FMRB_ERR_INVALID_PARAM;
            }
#ifdef FMRB_HAVE_CHECKPOINT
        } else if (attr->load_mode == FMRB_LOAD_MODE_CHECKPOINT) {
            if (!attr->filepath || attr->vm_type != FMRB_VM_TYPE_MRUBY) {
                FMRB_LOGE(TAG, "a checkpoint image needs a path and the mruby VM");
                return FMRB_ERR_INVALID_PARAM;
            }
#endif
        } else {
            FMRB_LOGE(TAG, "Invalid load_mode: %d", attr->load_mode);
            return FMRB_ERR_INVALID_PARAM;
        }
    }

    if (!out_id) {
        FMRB_LOGE(TAG, "out_id is NULL");
        return FMRB_ERR_INVALID_PARAM;
    }

    if (attr->type == APP_TYPE_USER_APP && !app_internal_ram_available(attr)) {
        return FMRB_ERR_NO_MEMORY;
    }

    int32_t idx = -1;
    fmrb_app_task_context_t* ctx = NULL;

    // Allocate context slot
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    idx = alloc_ctx_index(attr->app_id, attr->type);
    if (idx < 0) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_NO_RESOURCE;
    }

    ctx = &g_ctx_pool[idx];
    // A user app's pool is chosen under the same lock as its slot, and stored
    // before the slot leaves FREE: pick_user_pool reads the other slots'
    // mempool_id, so two launches at once cannot be handed the same pool.
    if (attr->type == APP_TYPE_USER_APP) {
        const int32_t pool = pick_user_pool(attr->large_memory);
        if (pool < 0) {
            fmrb_semaphore_give(g_ctx_lock);
            if (attr->large_memory && !all_user_pools_busy()) {
                // Room for an ordinary app, but not for this one.
                FMRB_LOGE(TAG, "[%s] No free LARGE memory pool (all %d in use)",
                          attr->name, FMRB_USER_APP_LARGE_POOL_COUNT);
                return FMRB_ERR_NO_POOL;
            }
            FMRB_LOGE(TAG, "[%s] No free app memory pool (all %d in use)",
                      attr->name, FMRB_USER_APP_POOL_COUNT + FMRB_USER_APP_LARGE_POOL_COUNT);
            return FMRB_ERR_NO_RESOURCE;
        }
        ctx->mempool_id = (enum FMRB_MEM_POOL_ID)pool;
    }
    transition_state(ctx, PROC_STATE_INIT);
    // Cleared under the lock that fmrb_app_launch_claim reads it with, before
    // the slot can be seen as anything but FREE by a launch on another task.
    ctx->launch_claimed = false;
    fmrb_semaphore_give(g_ctx_lock);

    // Initialize context fields
    ctx->app_id = idx;
    ctx->type = attr->type;
    ctx->vm_type = attr->vm_type;

    // Assign memory pool based on task type to avoid conflicts
    ctx->mem_handle = -1; //invalid
    ctx->est = NULL;      // never inherit a previous occupant's est handle
    switch (attr->type) {
        case APP_TYPE_KERNEL:
            ctx->mempool_id = POOL_ID_KERNEL;
            break;
        case APP_TYPE_SYSTEM_APP:
            if (idx == PROC_ID_SYSTEM_OVERLAY) {
                ctx->mempool_id = POOL_ID_SYSTEM_OVERLAY;
            } else {
                ctx->mempool_id = POOL_ID_SYSTEM_APP;
            }
            break;
        case APP_TYPE_USER_APP:
            if (idx >= PROC_ID_USER_APP0 && idx < PROC_ID_USER_APP_END) {
                // The pool was picked with the slot, above. The later ordinary
                // pools come from PSRAM on first use, so this is where a
                // machine without the PSRAM to spare says no; unwinding frees
                // the slot and with it the claim on the pool.
                if (!fmrb_mempool_reserve(ctx->mempool_id)) {
                    FMRB_LOGE(TAG, "[%s] No PSRAM for pool %d", attr->name, ctx->mempool_id);
                    unwind_err = FMRB_ERR_NO_MEMORY;
                    goto unwind;
                }
                FMRB_LOGI(TAG, "USER_APP pool: idx=%d mempool_id=%d (%s, %zu KB%s)",
                          idx, ctx->mempool_id,
                          fmrb_mempool_is_user_large(ctx->mempool_id) ? "large" : "ordinary",
                          fmrb_get_mempool_size(ctx->mempool_id) / 1024,
                          (fmrb_mempool_is_user_large(ctx->mempool_id) && !attr->large_memory)
                              ? ", the ordinary ones are busy" : "");
            } else {
                FMRB_LOGE(TAG, "Invalid USER_APP proc_id: %d", idx);
                goto unwind;
            }
            // Note: MRUBY uses estalloc which manages pool memory directly, so no TLSF handle needed.
            // A wasm app keeps its binary copy and its linear memory in the pool through this handle.
            if(ctx->vm_type == FMRB_VM_TYPE_LUA || ctx->vm_type == FMRB_VM_TYPE_BASIC ||
               ctx->vm_type == FMRB_VM_TYPE_MICROPYTHON || ctx->vm_type == FMRB_VM_TYPE_WASM){
                if (fmrb_mem_handle_exist(ctx->mempool_id) == 0) {
                    void* pool_ptr = fmrb_get_mempool_ptr(ctx->mempool_id);
                    size_t pool_size = fmrb_get_mempool_size(ctx->mempool_id);
                    if (pool_ptr && pool_size > 0) {
                        fmrb_mem_handle_t handle = fmrb_mem_create_handle(pool_ptr, pool_size, ctx->mempool_id);
                        ctx->mem_handle = handle;
                        if (ctx->mem_handle < 0) {
                            FMRB_LOGE(TAG, "[%s] Failed to create memory pool handle for pool_id=%d", attr->name, ctx->mempool_id);
                            goto unwind;
                        }
                        FMRB_LOGI(TAG, "[%s] Memory pool handle created: handle=%d, pool_id=%d, size=%zu", attr->name, handle, ctx->mempool_id, pool_size);
                    } else {
                        FMRB_LOGE(TAG, "[%s] Invalid memory pool: id=%d", attr->name, ctx->mempool_id);
                        goto unwind;
                    }
                } else {
                    FMRB_LOGI(TAG, "[%s] Memory pool handle already exists: id=%d", attr->name, ctx->mempool_id);
                }
            }
            break;
        default:
            FMRB_LOGE(TAG, "Unknown app type: %d", attr->type);
            goto unwind;
    }

    strncpy(ctx->app_name, attr->name, sizeof(ctx->app_name) - 1);
    ctx->app_name[sizeof(ctx->app_name) - 1] = '\0';

    // Copy filepath if provided (for FILE load mode, and a checkpoint image),
    // or the name a built-in app goes by as a path (builtin_path)
    if ((attr->load_mode == FMRB_LOAD_MODE_FILE ||
         attr->load_mode == FMRB_LOAD_MODE_CHECKPOINT) && attr->filepath) {
        strncpy(ctx->filepath, attr->filepath, sizeof(ctx->filepath) - 1);
        ctx->filepath[sizeof(ctx->filepath) - 1] = '\0';
    } else if (attr->vm_type != FMRB_VM_TYPE_NATIVE &&
               attr->load_mode == FMRB_LOAD_MODE_BYTECODE && attr->builtin_path) {
        strncpy(ctx->filepath, attr->builtin_path, sizeof(ctx->filepath) - 1);
        ctx->filepath[sizeof(ctx->filepath) - 1] = '\0';
    } else {
        ctx->filepath[0] = '\0';
    }

    // Set load mode and data pointer directly (no pointer tagging)
    if (attr->vm_type == FMRB_VM_TYPE_NATIVE) {
        // For native functions, store function pointer
        ctx->load_mode = FMRB_LOAD_MODE_BYTECODE;
        ctx->load_data = (void*)attr->native_func;
    } else if (attr->load_mode == FMRB_LOAD_MODE_BYTECODE) {
        ctx->load_mode = FMRB_LOAD_MODE_BYTECODE;
        ctx->load_data = (void*)attr->bytecode;
#ifdef FMRB_HAVE_CHECKPOINT
    } else if (attr->load_mode == FMRB_LOAD_MODE_CHECKPOINT) {
        // A checkpoint image (.ckpt): restored instead of compiled
        // (fmrb_app_checkpoint.c)
        ctx->load_mode = FMRB_LOAD_MODE_CHECKPOINT;
        ctx->load_data = (void*)ctx->filepath;
#endif
    } else {
        // For FILE mode, use ctx->filepath (copied above)
        ctx->load_mode = FMRB_LOAD_MODE_FILE;
        ctx->load_data = (void*)ctx->filepath;
    }
    ctx->single_instance = attr->single_instance;
#ifdef FMRB_HAVE_CHECKPOINT
    ctx->movable = attr->movable;
#endif
    ctx->exclusive_group[0] = '\0';
    if (attr->exclusive_group) {
        strncpy(ctx->exclusive_group, attr->exclusive_group, sizeof(ctx->exclusive_group) - 1);
        ctx->exclusive_group[sizeof(ctx->exclusive_group) - 1] = '\0';
    }
    ctx->headless = attr->headless;
    ctx->large_memory = attr->large_memory;
    ctx->wasm_memory_pages = attr->wasm_memory_pages;
    ctx->window_pos_x = attr->window_pos_x;
    ctx->window_pos_y = attr->window_pos_y;

    // Initialize window size based on app type
    const fmrb_system_config_t* sys_config = fmrb_kernel_get_config();
    if (attr->type == APP_TYPE_USER_APP && !ctx->headless) {
        // Use attr values if specified, otherwise use system defaults
        ctx->window_width = (attr->window_width > 0) ? attr->window_width : sys_config->default_user_app_width;
        ctx->window_height = (attr->window_height > 0) ? attr->window_height : sys_config->default_user_app_height;
    } else if (attr->type == APP_TYPE_SYSTEM_APP) {
        ctx->window_width = sys_config->display_width - sys_config->display_margin_x;
        ctx->window_height = sys_config->display_height - sys_config->display_margin_y;
    } else {
        ctx->window_width = 0;   // Headless
        ctx->window_height = 0;
    }

    // Initialize Z-order
    // Desktop with background canvas: main canvas at z=254 (foreground menu bar),
    // background canvas at z=0 (created later in _init)
    ctx->has_background_canvas = attr->has_background_canvas;
    ctx->bg_canvas_id = 0;
    ctx->fullscreen = attr->fullscreen;
    ctx->fullscreen_switchable = attr->fullscreen_switchable;
    ctx->fullscreen_flags = attr->fullscreen_flags;
    ctx->resizable = attr->resizable;
    ctx->min_window_width = attr->min_window_width;
    ctx->min_window_height = attr->min_window_height;
    ctx->rounded_corners = attr->rounded_corners;
    ctx->frameless = attr->frameless;
    ctx->window_drag = attr->window_drag;
    if (ctx->has_background_canvas) {
        ctx->z_order = 254;  // Main canvas is foreground (menu bar)
    } else if (strcmp(ctx->app_name, "system_overlay") == 0) {
        ctx->z_order = 254;
    } else {
        // Find max z_order among user apps (exclude z=0 and z=254)
        uint8_t max_z = 0;
        for (int32_t i = 0; i < FMRB_MAX_APPS; i++) {
            if (g_ctx_pool[i].state != PROC_STATE_FREE &&
                !g_ctx_pool[i].headless &&
                g_ctx_pool[i].z_order > max_z &&
                g_ctx_pool[i].z_order < 254) {
                max_z = g_ctx_pool[i].z_order;
            }
        }
        ctx->z_order = max_z + 1;
    }

    // Create semaphore
    ctx->semaphore = fmrb_semaphore_create_binary();
    if (!ctx->semaphore) {
        FMRB_LOGE(TAG, "[%s] Failed to create semaphore", ctx->app_name);
        goto unwind;
    }

    // Already in INIT state (set at line 735)

    // Create FreeRTOS task with flags from task config
    fmrb_base_type_t result;
    FMRB_LOGI(TAG, "fmrb_task_create_ex [%s] (flags=0x%02x)", ctx->app_name, (unsigned)attr->flags);
    result = fmrb_task_create_ex(
        app_task_main, ctx->app_name, attr->stack_words,
        ctx, attr->priority, &ctx->task, attr->flags);

    if (result != FMRB_PASS) {
#ifndef CONFIG_IDF_TARGET_LINUX
        FMRB_LOGE(TAG, "[%s] Failed to create task (stack=%u, free_internal=%u, free_psram=%u)",
                 ctx->app_name, (unsigned)attr->stack_words,
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                 (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
#else
        FMRB_LOGE(TAG, "[%s] Failed to create task (stack=%u)", ctx->app_name, (unsigned)attr->stack_words);
#endif
        goto unwind;
    }

    // Success - Note: Spawned task may have already started running
    // if its priority is higher than the current task
    *out_id = idx;
    FMRB_LOGI(TAG, "[%s gen=%u] Task spawned (id=%d, prio=%u)",
             ctx->app_name, ctx->gen, idx, attr->priority);
    {
        // Per-app internal-RAM cost lands in the same M-1 table as the boot
        // steps; diff against the previous line to price one app.
        char label[48];
        fmrb_snprintf(label, sizeof(label), "spawn:%s", ctx->app_name);
        fmrb_mem_log_boot_snapshot(label);
    }
    return FMRB_OK;

unwind:
    // Cleanup on failure
    FMRB_LOGW(TAG, "[%s gen=%u] Spawn failed, unwinding", ctx->app_name, ctx->gen);

    if (ctx->semaphore) {
        fmrb_semaphore_delete(ctx->semaphore);
        ctx->semaphore = NULL;
    }

    // Close VM based on type
    switch (ctx->vm_type) {
        case FMRB_VM_TYPE_MRUBY:
            if (ctx->mrb) {
                // Cleanup VM resources (unregister from HAL tick manager)
                fmrb_app_vm_cleanup(ctx->mrb);
                // No mrb_close() here: this runs in the spawner's task, and
                // mruby frees through the calling task's heap
                // (mrb_basic_alloc_func reads the current task's est), so a
                // close from here would free into the wrong pool. The VM has
                // run nothing yet and lives in the app's pool, which goes.
                ctx->mrb = NULL;
            }
            break;
        case FMRB_VM_TYPE_LUA:
            if (ctx->lua) {
                fmrb_lua_close(ctx->lua);
                ctx->lua = NULL;
            }
            break;
        case FMRB_VM_TYPE_BASIC:
            if (ctx->basic) {
                fmrb_basic_close(ctx->basic);
                ctx->basic = NULL;
            }
            break;
        case FMRB_VM_TYPE_MICROPYTHON:
            if (ctx->mp_active) {
                fmrb_mp_close(ctx);
                ctx->mp_active = false;
            }
            break;
        case FMRB_VM_TYPE_NATIVE:
        case FMRB_VM_TYPE_WASM:
            // No VM to close (a wasm app frees its module in its own task)
            break;
        case FMRB_VM_TYPE_MAX:
            // Not a valid VM type
            break;
    }

    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    free_ctx_index(idx);
    fmrb_semaphore_give(g_ctx_lock);

    return unwind_err;
}

/**
 * Time an app gets to shut itself down after a kill request before the forced
 * path takes over. One poll interval of a BASIC/Lua runtime is 10ms and an
 * mruby app answers within an on_update turn, so a second is generous; going
 * much higher only makes a hung app stall the caller for longer.
 */
#define KILL_GRACE_MS 1000
// Upper bound for waiting out a synchronous round trip before deleting anyway.
// Matches the longest timeout an app can be blocked in (the 30s file transfer),
// so a live-but-slow host always gets to finish and write its reply.
#define KILL_SYNC_WAIT_MS 30000
#define KILL_POLL_MS  10
// How long fmrb_app_reap waits for a stopping app to park.
#define REAP_PARK_WAIT_MS 1000
// How often the forced path reports that it is still waiting for the app's
// file operation to end (one File#write can take tens of seconds on flash).
#define KILL_FILE_WAIT_LOG_MS 5000

/**
 * Ask an app to terminate itself.
 *
 * "stop" is the same request the desktop close button sends: mruby apps handle
 * it in their own event loop and call destroy(), BASIC and Lua latch it in
 * fmrb_app_poll_exit_signal() and unwind. Either way the app reaches the
 * app_task_main cleanup block, which is the only code that frees its memory
 * handle, semaphore, canvases and message queue.
 *
 * should_exit is set as well: it is the signal that survives a full message
 * queue, and the notify wakes an app blocked in a wait.
 */
static void request_app_exit(fmrb_app_task_context_t* ctx, fmrb_task_handle_t task) {
    fmrb_msg_t msg = {
        .type = FMRB_MSG_TYPE_APP_CONTROL,
        .src_pid = PROC_ID_KERNEL,
    };
    uint8_t* d = msg.data;
    size_t p = 0;
    d[p++] = 0x81;  // fixmap 1
    d[p++] = 0xA3; memcpy(&d[p], "cmd", 3); p += 3;
    d[p++] = 0xA4; memcpy(&d[p], "stop", 4); p += 4;
    msg.size = p;
    fmrb_msg_send(ctx->app_id, &msg, 10);

    if (task) {
        fmrb_task_notify_give(task);
    }
}

/**
 * Tell the kernel an app is gone, the way the app itself would have.
 *
 * Only needed on the forced path: the kernel drives the window list refresh
 * and the desktop repaint off this notification, so without it the desktop
 * keeps showing a window for an app that no longer exists.
 */
static void notify_kernel_app_exited(fmrb_proc_id_t app_id) {
    fmrb_msg_t msg = {
        .type = FMRB_MSG_TYPE_APP_CONTROL,
        .src_pid = app_id,
    };
    uint8_t* d = msg.data;
    size_t p = 0;
    d[p++] = 0x82;  // fixmap 2
    d[p++] = 0xA3; memcpy(&d[p], "cmd", 3); p += 3;
    d[p++] = 0xA4; memcpy(&d[p], "exit", 4); p += 4;
    // Always true here: this is the forced path, which only runs for an app
    // that was told to end and would not.
    d[p++] = 0xA8; memcpy(&d[p], "expected", 8); p += 8;
    d[p++] = 0xC3;
    msg.size = p;
    fmrb_msg_send(PROC_ID_KERNEL, &msg, 10);
}

/**
 * Best effort resource release for the forced path.
 *
 * Mirrors the app_task_main cleanup block, minus the parts only the task
 * itself can do (freeing its script buffer). The VM heap lives in the memory
 * pool, so destroying the handle reclaims it; destroy_vm() still runs first
 * because it unregisters the VM from the HAL tick manager and a dangling
 * registration would outlive the task.
 *
 * The task must already be deleted when this runs: nothing here is safe
 * against the app touching the same fields concurrently.
 */
static void force_release_resources(fmrb_app_task_context_t* ctx,
                                    fmrb_task_handle_t task) {
    destroy_vm(ctx, true);

    // Its working directory: the next app in this slot starts at "/".
    fmrb_hal_file_cwd_forget(ctx->app_id);

    // The VM was dropped without mrb_close, so no gem's final hook ran: a
    // Spinel gem instance the app owned is still claimed and holds its pool.
    release_spinel_gems(ctx, task);

    fmrb_app_canvas_release_all(ctx);

    fmrb_msg_delete_queue(ctx->app_id);

    // The handle is only a lookup key in the resource tables, so releasing
    // after the delete is fine and it is the only order available here.
    fmrb_uart_release_owner((void *)task);
#if !defined(FMRB_PLATFORM_HOSTED)
    fmrb_midi_serial_release_owner((void *)task, (uint8_t)ctx->app_id);
#endif
#ifndef CONFIG_IDF_TARGET_LINUX
    hw_proxy_release_resources((hw_proxy_task_handle_t)task);
#endif

    if (ctx->mem_handle >= 0) {
        fmrb_mem_destroy_handle(ctx->mem_handle);
        ctx->mem_handle = -1;
    }
    if (ctx->semaphore) {
        fmrb_semaphore_delete(ctx->semaphore);
        ctx->semaphore = NULL;
    }
}

/**
 * Kill app: ask it to terminate itself, force only if it does not.
 *
 * Returns true once the slot is free. The cooperative path is not just
 * politeness -- a forced delete skips the app's cleanup block, which leaks the
 * memory pool handle, and a respawn of the same app then fails to allocate.
 */
bool fmrb_app_mark_expected_stop(int32_t id) {
    if (id < 0 || id >= FMRB_MAX_APPS) return false;
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    fmrb_app_task_context_t* ctx = &g_ctx_pool[id];
    const bool live = ctx->state != PROC_STATE_FREE;
    if (live) {
        ctx->expected_stop = true;
    }
    fmrb_semaphore_give(g_ctx_lock);
    return live;
}

bool fmrb_app_was_expected_stop(int32_t id) {
    if (id < 0 || id >= FMRB_MAX_APPS) return false;
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    const bool expected = g_ctx_pool[id].expected_stop;
    fmrb_semaphore_give(g_ctx_lock);
    return expected;
}

bool fmrb_app_kill(int32_t id) {
    if (id < 0 || id >= FMRB_MAX_APPS) return false;

    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    fmrb_app_task_context_t* ctx = &g_ctx_pool[id];

    // INIT counts: an app can wedge inside create_vm, and for MicroPython that
    // means it holds the single-instance lock, so refusing to kill it locks
    // out every later Python app until the next reboot.
    if (ctx->state != PROC_STATE_RUNNING && ctx->state != PROC_STATE_SUSPENDED &&
        ctx->state != PROC_STATE_INIT) {
        FMRB_LOGW(TAG, "[%s] Cannot kill app in state %s", ctx->app_name, state_str(ctx->state));
        fmrb_semaphore_give(g_ctx_lock);
        return false;
    }

    // Leave the state alone: the app's own exit path moves it to STOPPING once
    // its resources are gone, and that is what this function waits for.
    ctx->should_exit = true;
    // Whatever happens from here -- the app answers, or the forced path below
    // deletes its task -- it ended because it was told to.
    ctx->expected_stop = true;
    fmrb_task_handle_t task = ctx->task;
    const uint32_t gen = ctx->gen;
    fmrb_semaphore_give(g_ctx_lock);

    request_app_exit(ctx, task);

    uint32_t grace_ms = KILL_GRACE_MS;
    for (uint32_t waited = 0; waited < grace_ms; waited += KILL_POLL_MS) {
        fmrb_task_delay(FMRB_MS_TO_TICKS(KILL_POLL_MS));

        fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
        const fmrb_proc_state_t state = ctx->state;
        const bool reused = ctx->gen != gen;
        const bool parked = ctx->parked;
        fmrb_semaphore_give(g_ctx_lock);

        if (reused || state == PROC_STATE_FREE) {
            // The kernel reaper got there first (or the slot was respawned).
            FMRB_LOGI(TAG, "[%s gen=%u] Exited on request", ctx->app_name, gen);
            return true;
        }
        if (state == PROC_STATE_STOPPING && !parked) {
            // The app answered and is releasing its resources itself; it
            // still has a log line and its exit message to send after
            // publishing STOPPING. Deleting it now could cut one of those
            // short with its lock held, so wait for it to park -- with the
            // longer bound, since the cleanup is under way rather than
            // ignored.
            grace_ms = KILL_SYNC_WAIT_MS;
            continue;
        }
        if (state == PROC_STATE_STOPPING) {
            // Cleanup done and the task is parked. Reap it here instead of
            // waiting for the kernel to process the exit notification, so the
            // caller can respawn immediately. The kernel's later reap of the
            // same pid is a no-op (fmrb_app_reap rejects a re-used slot).
            //
            // INIT is deliberately not accepted here. It was unreachable while
            // only RUNNING/SUSPENDED could be killed, and now that a kill may
            // start in INIT it means "still inside create_vm", not "parked" -
            // that app has to go through the forced path below, which is where
            // the mutex barriers are.
            FMRB_LOGI(TAG, "[%s gen=%u] Exited on request, reaping", ctx->app_name, gen);
            return fmrb_app_reap(id);
        }
    }

    // Forced path: the app never answered. Everything below is what the app
    // would have done for itself; see force_release_resources for what cannot
    // be recovered from here.
    FMRB_LOGW(TAG, "[%s gen=%u] No response in %ums, forcing termination",
              ctx->app_name, gen, KILL_GRACE_MS);

    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    if (ctx->gen != gen) {
        fmrb_semaphore_give(g_ctx_lock);
        return true;  // slot moved on under us
    }
    transition_state(ctx, PROC_STATE_STOPPING);
    task = ctx->task;
    ctx->task = 0;  // prevent double-delete from a subsequent reap
    fmrb_semaphore_give(g_ctx_lock);

    // The app may be parked in a synchronous round trip whose reply context is
    // on its own stack (graphics sync commands, file transfer). Deleting it
    // there leaves host_task or the transport about to write into a stack that
    // will be reused, so wait for the round trip to end instead. Two ways out:
    // the reply arrives and the app wakes up - and since should_exit is
    // already set, its VM hook turns this into a cooperative exit before we
    // get here - or the link is dead, the reply never comes, and the callback
    // that would have corrupted memory never runs either, so deleting after
    // the bound is safe.
    if (ctx->sync_io_depth) {
        FMRB_LOGW(TAG, "[%s gen=%u] In a sync round trip; waiting up to %ums",
                  ctx->app_name, gen, KILL_SYNC_WAIT_MS);
        for (uint32_t waited = 0;
             waited < KILL_SYNC_WAIT_MS && ctx->sync_io_depth && ctx->gen == gen;
             waited += KILL_POLL_MS) {
            fmrb_task_delay(FMRB_MS_TO_TICKS(KILL_POLL_MS));
        }
        fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
        const bool gone = (ctx->gen != gen) || (ctx->state == PROC_STATE_FREE);
        fmrb_semaphore_give(g_ctx_lock);
        if (gone) {
            // Woke up and exited cooperatively while we waited.
            FMRB_LOGI(TAG, "[%s gen=%u] Sync round trip ended in a clean exit",
                      ctx->app_name, gen);
            return true;
        }
        if (ctx->sync_io_depth) {
            FMRB_LOGW(TAG, "[%s gen=%u] Sync round trip did not end in %ums; "
                      "deleting anyway", ctx->app_name, gen, KILL_SYNC_WAIT_MS);
        }
    }

    if (task) {
        // The file HAL lock is held across the delete, not just touched: a
        // file operation is not a short window (a File#write can run for tens
        // of seconds on flash) and the app goes straight into the next one.
        // Inside it the app also holds the filesystem's own mutex (LittleFS),
        // so deleting it there left every later file access, from any task,
        // waiting forever (doc/fs_kill_hang). Holding the lock, the app is
        // either outside every file operation or waiting for this lock, and
        // both are safe to delete. No bound: the operation always ends unless
        // the filesystem itself is dead, and deleting would not help then.
        uint32_t file_wait_ms = 0;
        while (!fmrb_hal_file_lock(KILL_FILE_WAIT_LOG_MS)) {
            file_wait_ms += KILL_FILE_WAIT_LOG_MS;
            FMRB_LOGW(TAG, "[%s gen=%u] Waiting for a file operation to end (%ums)",
                      ctx->app_name, gen, file_wait_ms);
        }
        // Same guard, not compensation, for the two short windows: a FreeRTOS
        // mutex can only be released by its owner, so a task deleted inside
        // one of these would hold it for good - registry lock lost means every
        // task's next send or receive blocks, MicroPython lock lost means no
        // Python app ever starts again. Each is held across the delete, like
        // the file lock; deleting a task that is merely *waiting* for one is
        // safe, FreeRTOS takes it off the event list.
        //
        // Order: file, registry, MicroPython, released in reverse. Only this
        // path nests them. Elsewhere none of the three is taken while another
        // is held (the registry and MicroPython windows take no lock and
        // touch no file, and no file operation sends a message or touches
        // the Python instance), so this order cannot meet an opposite one.
        const bool registry_taken = fmrb_msg_registry_lock();
        const bool mp_taken = fmrb_mp_lock();
        fmrb_task_delete(task);
        fmrb_mp_unlock(mp_taken);
        fmrb_msg_registry_unlock(registry_taken);
        // Still under the file lock, so no new task can have opened a file
        // under this (now freed) handle yet.
        const size_t closed = fmrb_hal_file_close_owned_locked(task);
        fmrb_hal_file_unlock();
        if (closed) {
            FMRB_LOGW(TAG, "[%s gen=%u] Closed %u file(s) left open; a file being "
                      "written keeps what was written before the kill",
                      ctx->app_name, gen, (unsigned)closed);
        }
    }
    force_release_resources(ctx, task);

    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    if (ctx->state == PROC_STATE_STOPPING) {
        transition_state(ctx, PROC_STATE_FREE);
    }
    fmrb_semaphore_give(g_ctx_lock);

    notify_kernel_app_exited(ctx->app_id);

    FMRB_LOGW(TAG, "[%s gen=%u] Killed by force; system may be degraded "
              "(a GFX queue slot and a transfer buffer can be lost per forced "
              "kill) - collect logs and reboot when convenient",
              ctx->app_name, gen);
    return true;
}

/**
 * Reap a parked app task: delete its FreeRTOS task and free the slot.
 *
 * Called by the kernel after receiving an exit notification from an app that
 * has finished its own resource cleanup and parked itself in app_task_main().
 * Deleting the task from another context avoids the SMP self-delete races
 * (TLS destructor + IDLE-task TCB reclaim) that previously left stale
 * entries in the task monitor table.
 *
 * Idempotent: returns true if the slot was already freed.
 */
bool fmrb_app_reap(int32_t id) {
    if (id < 0 || id >= FMRB_MAX_APPS) return false;

    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    fmrb_app_task_context_t* ctx = &g_ctx_pool[id];

    // Already reaped or never spawned
    if (ctx->state == PROC_STATE_FREE) {
        fmrb_semaphore_give(g_ctx_lock);
        return true;
    }

    // Reap from STOPPING (normal exit) or INIT (setup failed early).
    // RUNNING/SUSPENDED here is the expected case for the early "exit"
    // notification sent from Ruby's FmrbApp#destroy before the C-side
    // app_task_main cleanup runs — silently skip; the second exit
    // notification (from app_task_main, after STOPPING) will reap.
    if (ctx->state != PROC_STATE_STOPPING && ctx->state != PROC_STATE_INIT) {
        fmrb_semaphore_give(g_ctx_lock);
        return false;
    }

    // The exit notification that brings the kernel here is sent before the
    // task parks, and the task is deleted outright: wait until it is past
    // its last log line and message send (see the parked field). That is a
    // few instructions after the send, so the bound only matters if the app
    // never gets there; then delete anyway rather than hold the slot.
    for (uint32_t waited = 0; ctx->task && !ctx->parked && waited < REAP_PARK_WAIT_MS;
         waited += KILL_POLL_MS) {
        const uint32_t gen_before = ctx->gen;
        fmrb_semaphore_give(g_ctx_lock);
        fmrb_task_delay(FMRB_MS_TO_TICKS(KILL_POLL_MS));
        fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
        if (ctx->gen != gen_before || ctx->state == PROC_STATE_FREE) {
            // Reaped by someone else meanwhile (fmrb_app_kill).
            fmrb_semaphore_give(g_ctx_lock);
            return true;
        }
    }
    if (ctx->task && !ctx->parked) {
        FMRB_LOGW(TAG, "[%s gen=%u] Not parked after %ums; reaping anyway",
                  ctx->app_name, ctx->gen, (unsigned)REAP_PARK_WAIT_MS);
    }

    fmrb_task_handle_t task = ctx->task;
    ctx->task = 0;
    transition_state(ctx, PROC_STATE_FREE);
    uint32_t gen = ctx->gen;
    const char* name = ctx->app_name;
    fmrb_semaphore_give(g_ctx_lock);

    // Delete task outside the lock (unregister_task + vTaskDelete)
    if (task) {
        fmrb_task_delete(task);
    }

    FMRB_LOGI(TAG, "[%s gen=%u] Reaped", name, gen);
    return true;
}

/**
 * Stop app (graceful shutdown)
 */
bool fmrb_app_stop(int32_t id) {
    // Same as kill: that path asks the app to terminate itself first and only
    // forces the delete when the app does not answer.
    return fmrb_app_kill(id);
}

/**
 * Suspend app
 */
bool fmrb_app_suspend(int32_t id) {
    if (id < 0 || id >= FMRB_MAX_APPS) return false;

    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    fmrb_app_task_context_t* ctx = &g_ctx_pool[id];

    if (ctx->state != PROC_STATE_RUNNING) {
        fmrb_semaphore_give(g_ctx_lock);
        return false;
    }

    transition_state(ctx, PROC_STATE_SUSPENDED);
    fmrb_task_handle_t task = ctx->task;
    uint16_t canvas_id = ctx->canvas_id;
    uint16_t bg_canvas_id = ctx->bg_canvas_id;
    uint16_t extra_ids[FMRB_APP_MAX_EXTRA_CANVAS];
    memcpy(extra_ids, ctx->extra_canvas_ids, sizeof(extra_ids));
    bool has_bg = ctx->has_background_canvas;
    bool headless = ctx->headless;
    fmrb_semaphore_give(g_ctx_lock);

    if (task) {
        fmrb_task_suspend(task);
        FMRB_LOGI(TAG, "[%s gen=%u] Suspended", ctx->app_name, ctx->gen);

        // Hide canvas on suspend
        if (!headless && canvas_id > 0) {
            fmrb_link_graphics_set_canvas_visible_t cmd = {
                .canvas_id = canvas_id,
                .visible = 0
            };
            fmrb_transport_send(
                FMRB_LINK_TYPE_GRAPHICS,
                FMRB_LINK_GFX_SET_CANVAS_VISIBLE,
                (const uint8_t*)&cmd,
                sizeof(cmd),
                FMRB_TRANSPORT_TIMEOUT_DEFAULT
            );
            if (has_bg && bg_canvas_id > 0) {
                cmd.canvas_id = bg_canvas_id;
                fmrb_transport_send(
                    FMRB_LINK_TYPE_GRAPHICS,
                    FMRB_LINK_GFX_SET_CANVAS_VISIBLE,
                    (const uint8_t*)&cmd,
                    sizeof(cmd),
                    FMRB_TRANSPORT_TIMEOUT_DEFAULT
                );
            }
            for (int i = 0; i < FMRB_APP_MAX_EXTRA_CANVAS; i++) {
                if (extra_ids[i] == 0) continue;
                cmd.canvas_id = extra_ids[i];
                fmrb_transport_send(
                    FMRB_LINK_TYPE_GRAPHICS,
                    FMRB_LINK_GFX_SET_CANVAS_VISIBLE,
                    (const uint8_t*)&cmd,
                    sizeof(cmd),
                    FMRB_TRANSPORT_TIMEOUT_DEFAULT
                );
            }
        }

        return true;
    }

    return false;
}

/**
 * Resume app
 */
bool fmrb_app_resume(int32_t id) {
    if (id < 0 || id >= FMRB_MAX_APPS) return false;

    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    fmrb_app_task_context_t* ctx = &g_ctx_pool[id];

    if (ctx->state != PROC_STATE_SUSPENDED) {
        fmrb_semaphore_give(g_ctx_lock);
        return false;
    }

    transition_state(ctx, PROC_STATE_RUNNING);
    fmrb_task_handle_t task = ctx->task;
    uint16_t canvas_id = ctx->canvas_id;
    uint16_t bg_canvas_id = ctx->bg_canvas_id;
    uint16_t extra_ids[FMRB_APP_MAX_EXTRA_CANVAS];
    memcpy(extra_ids, ctx->extra_canvas_ids, sizeof(extra_ids));
    bool has_bg = ctx->has_background_canvas;
    bool headless = ctx->headless;
    fmrb_semaphore_give(g_ctx_lock);

    if (task) {
        fmrb_task_resume(task);
        FMRB_LOGI(TAG, "[%s gen=%u] Resumed", ctx->app_name, ctx->gen);

        // Show canvas on resume
        if (!headless && canvas_id > 0) {
            fmrb_link_graphics_set_canvas_visible_t cmd = {
                .canvas_id = canvas_id,
                .visible = 1
            };
            fmrb_transport_send(
                FMRB_LINK_TYPE_GRAPHICS,
                FMRB_LINK_GFX_SET_CANVAS_VISIBLE,
                (const uint8_t*)&cmd,
                sizeof(cmd),
                FMRB_TRANSPORT_TIMEOUT_DEFAULT
            );
            if (has_bg && bg_canvas_id > 0) {
                cmd.canvas_id = bg_canvas_id;
                fmrb_transport_send(
                    FMRB_LINK_TYPE_GRAPHICS,
                    FMRB_LINK_GFX_SET_CANVAS_VISIBLE,
                    (const uint8_t*)&cmd,
                    sizeof(cmd),
                    FMRB_TRANSPORT_TIMEOUT_DEFAULT
                );
            }
            for (int i = 0; i < FMRB_APP_MAX_EXTRA_CANVAS; i++) {
                if (extra_ids[i] == 0) continue;
                cmd.canvas_id = extra_ids[i];
                fmrb_transport_send(
                    FMRB_LINK_TYPE_GRAPHICS,
                    FMRB_LINK_GFX_SET_CANVAS_VISIBLE,
                    (const uint8_t*)&cmd,
                    sizeof(cmd),
                    FMRB_TRANSPORT_TIMEOUT_DEFAULT
                );
            }
        }

        return true;
    }

    return false;
}

/**
 * Ask an app for a full collection (the debug server's "gc"). Only the
 * engines whose message wait looks at gc_req answer: mruby (_spin, the mruby
 * kernel's receive) and Spinel (the app and kernel receive shims).
 */
int fmrb_app_gc_request(int32_t id, uint32_t* gen, uint32_t* seq) {
    if (id < 0 || id >= FMRB_MAX_APPS || !gen || !seq) return FMRB_APP_GC_SKIPPED;
    int r = FMRB_APP_GC_SKIPPED;
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    fmrb_app_task_context_t* ctx = &g_ctx_pool[id];
    if (ctx->state == PROC_STATE_RUNNING &&
        (ctx->vm_type == FMRB_VM_TYPE_MRUBY || ctx->vm_type == FMRB_VM_TYPE_NATIVE)) {
        uint32_t next = ctx->gc_req + 1;
        __atomic_store_n(&ctx->gc_req, next, __ATOMIC_RELEASE);
        *gen = ctx->gen;
        *seq = next;
        r = FMRB_APP_GC_PENDING;
    }
    fmrb_semaphore_give(g_ctx_lock);
    return r;
}

int fmrb_app_gc_poll(int32_t id, uint32_t gen, uint32_t seq) {
    if (id < 0 || id >= FMRB_MAX_APPS) return FMRB_APP_GC_GONE;
    int r;
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    fmrb_app_task_context_t* ctx = &g_ctx_pool[id];
    if (ctx->gen != gen || (ctx->state != PROC_STATE_RUNNING &&
                            ctx->state != PROC_STATE_SUSPENDED)) {
        r = FMRB_APP_GC_GONE;
    } else if (__atomic_load_n(&ctx->gc_done, __ATOMIC_ACQUIRE) == seq) {
        r = FMRB_APP_GC_DONE;
    } else {
        r = FMRB_APP_GC_PENDING;
    }
    fmrb_semaphore_give(g_ctx_lock);
    return r;
}

#define FMRB_APP_GC_WAIT_MS_DEFAULT 3000
#define FMRB_APP_GC_POLL_MS         10

/**
 * Ask every running app (or pid alone) for a collection and wait for them:
 * the debug server's "gc" and devctl's /sys/gc share it.
 */
int32_t fmrb_app_gc_all(int32_t pid, int max_ms, bool (*skip)(int pid),
                        fmrb_app_info_t* list, int* status) {
    if (!list || !status) return 0;
    int32_t n = fmrb_app_ps(list, FMRB_MAX_APPS);
    if (n < 0) n = 0;
    uint32_t gen[FMRB_MAX_APPS];
    uint32_t seq[FMRB_MAX_APPS];
    int32_t m = 0;
    for (int32_t i = 0; i < n; i++) {
        if (pid >= 0 && list[i].app_id != pid) continue;
        list[m] = list[i];
        if (skip && skip(list[m].app_id)) {
            status[m] = FMRB_APP_GC_SKIPPED;
        } else {
            status[m] = fmrb_app_gc_request(list[m].app_id, &gen[m], &seq[m]);
        }
        m++;
    }

    int wait_ms = max_ms > 0 ? max_ms : FMRB_APP_GC_WAIT_MS_DEFAULT;
    fmrb_time_t deadline = fmrb_hal_time_get_us() + (fmrb_time_t)wait_ms * 1000;
    for (;;) {
        bool pending = false;
        for (int32_t i = 0; i < m; i++) {
            if (status[i] != FMRB_APP_GC_PENDING) continue;
            status[i] = fmrb_app_gc_poll(list[i].app_id, gen[i], seq[i]);
            if (status[i] == FMRB_APP_GC_PENDING) pending = true;
        }
        if (!pending || fmrb_hal_time_get_us() >= deadline) break;
        fmrb_task_delay_ms(FMRB_APP_GC_POLL_MS);
    }
    return m;
}

const char* fmrb_app_gc_status_name(int status) {
    switch (status) {
        case FMRB_APP_GC_DONE:    return "done";
        case FMRB_APP_GC_PENDING: return "timeout";
        case FMRB_APP_GC_GONE:    return "gone";
        default:                  return "skipped";
    }
}

/**
 * Get app list (ps-style)
 */
int32_t fmrb_app_ps(fmrb_app_info_t* list, int32_t max_count) {
    if (!list || max_count <= 0) return 0;

    int32_t count = 0;
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);

    for (int32_t i = 0; i < FMRB_MAX_APPS && count < max_count; i++) {
        fmrb_app_task_context_t* ctx = &g_ctx_pool[i];
        if (ctx->state == PROC_STATE_FREE) continue;

        list[count].app_id = ctx->app_id;
        list[count].state = ctx->state;
        list[count].type = ctx->type;
        strncpy(list[count].app_name, ctx->app_name, sizeof(list[count].app_name) - 1);
        list[count].gen = ctx->gen;
        list[count].task = ctx->task;
        list[count].stack_high_water = (ctx->task && ctx->state != PROC_STATE_STOPPING)
                                        ? fmrb_task_get_stack_high_water_mark(ctx->task)
                                        : 0;
        list[count].headless = ctx->headless;

        // Get memory statistics based on VM type
        list[count].vm_type = ctx->vm_type;

        switch (ctx->vm_type) {
            case FMRB_VM_TYPE_MRUBY: {
                if (ctx->est) {
                    size_t total, used, free;
                    int32_t frag;
                    if (mrb_get_estalloc_stats(ctx->est, &total, &used, &free, &frag) == 0) {
                        list[count].mem_total = total;
                        list[count].mem_used = used;
                        list[count].mem_free = free;
                        list[count].mem_frag = frag;
                    } else {
                        list[count].mem_total = 0;
                        list[count].mem_used = 0;
                        list[count].mem_free = 0;
                        list[count].mem_frag = 0;
                    }
                } else {
                    list[count].mem_total = 0;
                    list[count].mem_used = 0;
                    list[count].mem_free = 0;
                    list[count].mem_frag = 0;
                }
                break;
            }
            case FMRB_VM_TYPE_LUA: {
                if (ctx->mem_handle >= 0) {
                    fmrb_pool_stats_t stats;
                    if (fmrb_mem_get_stats(ctx->mem_handle, &stats) == 0) {
                        list[count].mem_total = stats.total_size;
                        list[count].mem_used = stats.used_size;
                        list[count].mem_free = stats.free_size;
                        list[count].mem_frag = stats.used_blocks + stats.free_blocks;
                    } else {
                        list[count].mem_total = 0;
                        list[count].mem_used = 0;
                        list[count].mem_free = 0;
                        list[count].mem_frag = 0;
                    }
                } else {
                    list[count].mem_total = 0;
                    list[count].mem_used = 0;
                    list[count].mem_free = 0;
                    list[count].mem_frag = 0;
                }
                break;
            }
            case FMRB_VM_TYPE_BASIC:
            case FMRB_VM_TYPE_MICROPYTHON: {
                if (ctx->mem_handle >= 0) {
                    fmrb_pool_stats_t stats;
                    if (fmrb_mem_get_stats(ctx->mem_handle, &stats) == 0) {
                        list[count].mem_total = stats.total_size;
                        list[count].mem_used = stats.used_size;
                        list[count].mem_free = stats.free_size;
                        list[count].mem_frag = stats.used_blocks + stats.free_blocks;
                    } else {
                        list[count].mem_total = 0;
                        list[count].mem_used = 0;
                        list[count].mem_free = 0;
                        list[count].mem_frag = 0;
                    }
                } else {
                    list[count].mem_total = 0;
                    list[count].mem_used = 0;
                    list[count].mem_free = 0;
                    list[count].mem_frag = 0;
                }
                break;
            }
            case FMRB_VM_TYPE_NATIVE: {
                // Spinel instance: pool stats come from its estalloc backend,
                // same as mruby.
                size_t total, used, free;
                int32_t frag;
                if (ctx->est &&
                    mrb_get_estalloc_stats(ctx->est, &total, &used, &free, &frag) == 0) {
                    list[count].mem_total = total;
                    list[count].mem_used = used;
                    list[count].mem_free = free;
                    list[count].mem_frag = frag;
                } else {
                    list[count].mem_total = 0;
                    list[count].mem_used = 0;
                    list[count].mem_free = 0;
                    list[count].mem_frag = 0;
                }
                break;
            }
            default:
                // Unknown - no memory stats available
                list[count].mem_total = 0;
                list[count].mem_used = 0;
                list[count].mem_free = 0;
                list[count].mem_frag = 0;
                break;
        }

        list[count].exc_hw = 0;
        list[count].catch_hw = 0;
#ifdef FMRB_HAVE_SPINEL_HOST
        if (ctx->vm_type == FMRB_VM_TYPE_NATIVE && ctx->est) {
            int exc_hw = 0, catch_hw = 0;
            if (fmrb_spinel_instance_exc_hw(ctx->est, &exc_hw, &catch_hw) == 0) {
                list[count].exc_hw = exc_hw;
                list[count].catch_hw = catch_hw;
            }
        }
#endif

        count++;
    }

    fmrb_semaphore_give(g_ctx_lock);
    return count;
}

/**
 * Get context by ID
 */
fmrb_app_task_context_t* fmrb_app_get_context_by_id(int32_t id) {
    if (id < 0 || id >= FMRB_MAX_APPS) return NULL;

    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    fmrb_app_task_context_t* ctx = &g_ctx_pool[id];
    if (ctx->state == PROC_STATE_FREE) ctx = NULL;
    fmrb_semaphore_give(g_ctx_lock);

    return ctx;
}

//called from mruby alloc.c
void* fmrb_get_current_est(void)
{
    fmrb_app_task_context_t *ctx = fmrb_current();
    //ESP_LOGI(TAG, "get  estalloc: app = %s est = %p", ctx->app_name ,ctx->est);
    return ctx->est;
}

//called from mruby alloc.c
void fmrb_set_current_est(void* est)
{
    fmrb_app_task_context_t *ctx = fmrb_current();
    FMRB_LOGD(TAG, "init estalloc: app = %s est = %p", ctx->app_name, est);
    ctx->est = est;
}

fmrb_err_t fmrb_app_spinel_claim(fmrb_app_task_context_t* ctx, const void* program)
{
    const fmrb_app_task_context_t* owner = NULL;
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    for (int32_t i = 0; i < FMRB_MAX_APPS; i++) {
        const fmrb_app_task_context_t* other = &g_ctx_pool[i];
        if (other != ctx && other->state != PROC_STATE_FREE &&
            other->spinel_program == program) {
            owner = other;
            break;
        }
    }
    if (!owner) {
        ctx->spinel_program = program;
    }
    fmrb_semaphore_give(g_ctx_lock);

    if (owner) {
        // Reported like a refused Python app: from the launcher a silent
        // refusal would look like the double-click did nothing.
        FMRB_LOGE(TAG, "[%s] Already running as pid %d; one at a time",
                  ctx->app_name, (int)owner->app_id);
        set_last_error(ctx,
                       "This app is already running.\n"
                       "Only one copy of it can run at a time.", NULL);
        notify_error_to_kernel(ctx);
        return FMRB_ERR_BUSY;
    }
    return FMRB_OK;
}

void fmrb_app_spinel_release(fmrb_app_task_context_t* ctx)
{
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    ctx->spinel_program = NULL;
    fmrb_semaphore_give(g_ctx_lock);
}

/*
 * The mruby VM of the calling task, or NULL when this task runs none.
 *
 * Called from the compiler's prism allocator (lib/upstream/patch/compiler/
 * mruby-compiler2-ccontext.c), which used to allocate through one
 * process-wide mrb_state -- whichever VM compiled last. One VM per app on its
 * own task makes that the wrong VM as often as the right one, and a Spinel app
 * (the editor) has no VM at all. Tasks with no app context (the host task) and
 * apps running another runtime answer NULL, which is what the allocator wants:
 * fall back to this task's own heap.
 */
void* fmrb_current_compile_mrb(void)
{
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (!ctx || ctx->vm_type != FMRB_VM_TYPE_MRUBY) return NULL;
    return ctx->mrb;
}

/**
 * Get window information list for all active apps
 * Returns array of window info (pid, x, y, width, height) for RUNNING/SUSPENDED apps
 */
int32_t fmrb_app_get_window_list(fmrb_window_info_t* list, int32_t max_count) {
    if (!list || max_count <= 0) return 0;

    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);

    int32_t count = 0;
    for (int32_t i = 0; i < FMRB_MAX_APPS && count < max_count; i++) {
        fmrb_app_task_context_t* ctx = &g_ctx_pool[i];

        // Only include RUNNING or SUSPENDED apps with visible windows
        if ((ctx->state == PROC_STATE_RUNNING || ctx->state == PROC_STATE_SUSPENDED) &&
            !ctx->headless && ctx->window_width > 0 && ctx->window_height > 0) {

            list[count].pid = (uint8_t)ctx->app_id;
            strncpy(list[count].app_name, ctx->app_name, FMRB_MAX_APP_NAME - 1);
            list[count].app_name[FMRB_MAX_APP_NAME - 1] = '\0';
            list[count].x = ctx->window_pos_x;
            list[count].y = ctx->window_pos_y;
            list[count].width = ctx->window_width;
            list[count].height = ctx->window_height;
            list[count].z_order = ctx->z_order;
            list[count].fullscreen = ctx->fullscreen;
            list[count].resizable = ctx->resizable;
            list[count].min_width = ctx->min_window_width;
            list[count].min_height = ctx->min_window_height;
            list[count].frameless = ctx->frameless;
            list[count].drag = ctx->window_drag;

            count++;
        }
    }

    fmrb_semaphore_give(g_ctx_lock);
    return count;
}
// Z-order threshold for reordering (leave some headroom before uint8_t max)
#define FMRB_Z_ORDER_REORDER_THRESHOLD 20

/**
 * Reorder all z_order values to compact them
 * system_desktop stays at Z=0, system_overlay stays at Z=254, others are reassigned sequentially
 */
static void reorder_z_orders(void) {
    // Collect user app windows (excluding desktop, overlay, and headless)
    fmrb_app_task_context_t* windows[FMRB_MAX_APPS];
    int32_t count = 0;

    for (int32_t i = 0; i < FMRB_MAX_APPS; i++) {
        fmrb_app_task_context_t* ctx = &g_ctx_pool[i];
        if ((ctx->state == PROC_STATE_RUNNING || ctx->state == PROC_STATE_SUSPENDED) &&
            !ctx->headless &&
            strcmp(ctx->app_name, "system_desktop") != 0 &&
            strcmp(ctx->app_name, "system_overlay") != 0) {
            windows[count++] = ctx;
        }
    }

    // Sort by current z_order (bubble sort - simple for small arrays)
    for (int32_t i = 0; i < count - 1; i++) {
        for (int32_t j = 0; j < count - i - 1; j++) {
            if (windows[j]->z_order > windows[j + 1]->z_order) {
                fmrb_app_task_context_t* temp = windows[j];
                windows[j] = windows[j + 1];
                windows[j + 1] = temp;
            }
        }
    }

    // Reassign z_order sequentially starting from 1
    // (system_gui stays at 0)
    for (int32_t i = 0; i < count; i++) {
        uint8_t old_z = windows[i]->z_order;
        windows[i]->z_order = i + 1;

        if (old_z != windows[i]->z_order) {
            FMRB_LOGI(TAG, "Reordered '%s' (PID %d): Z %d -> %d",
                      windows[i]->app_name, windows[i]->app_id, old_z, windows[i]->z_order);

            // Send updated z_order to Host
            fmrb_link_graphics_set_window_order_t cmd = {
                .canvas_id = windows[i]->canvas_id,
                .z_order = (int16_t)windows[i]->z_order
            };

            fmrb_transport_send(
                FMRB_LINK_TYPE_GRAPHICS,
                FMRB_LINK_GFX_SET_WINDOW_ORDER,
                (const uint8_t*)&cmd,
                sizeof(cmd),
                FMRB_TRANSPORT_TIMEOUT_DEFAULT
            );
        }
    }

    FMRB_LOGI(TAG, "Z-order reordering complete (%d windows)", count);
}

/**
 * Bring window to front by updating z_order
 * System/gui_app (z=0) cannot be brought to front
 * Automatically reorders when z_order exceeds threshold
 */
fmrb_err_t fmrb_app_bring_to_front(uint8_t pid) {
    if (pid >= FMRB_MAX_APPS) {
        return FMRB_ERR_INVALID_PARAM;
    }

    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);

    fmrb_app_task_context_t* target_ctx = &g_ctx_pool[pid];

    // Check if target app exists and has a window
    if (target_ctx->state != PROC_STATE_RUNNING && target_ctx->state != PROC_STATE_SUSPENDED) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_STATE;
    }

    if (target_ctx->headless) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_PARAM;
    }

    // system_desktop has fixed z-order (z=0 bg + z=254 fg)
    if (strcmp(target_ctx->app_name, "system_desktop") == 0) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_OK;
    }

    // Find current max z_order (excluding desktop and overlay)
    uint8_t max_z = 0;
    for (int32_t i = 0; i < FMRB_MAX_APPS; i++) {
        fmrb_app_task_context_t* ctx = &g_ctx_pool[i];
        if ((ctx->state == PROC_STATE_RUNNING || ctx->state == PROC_STATE_SUSPENDED) &&
            !ctx->headless &&
            strcmp(ctx->app_name, "system_desktop") != 0 &&
            ctx->z_order > max_z) {
            max_z = ctx->z_order;
        }
    }

    // If already at front, do nothing
    if (target_ctx->z_order == max_z) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_OK;
    }

    // Check if we need to reorder due to threshold
    if (max_z >= FMRB_Z_ORDER_REORDER_THRESHOLD) {
        FMRB_LOGI(TAG, "Z-order reached threshold (%d >= %d), reordering...",
                  max_z, FMRB_Z_ORDER_REORDER_THRESHOLD);
        reorder_z_orders();

        // After reordering, find new max_z
        max_z = 0;
        for (int32_t i = 0; i < FMRB_MAX_APPS; i++) {
            fmrb_app_task_context_t* ctx = &g_ctx_pool[i];
            if ((ctx->state == PROC_STATE_RUNNING || ctx->state == PROC_STATE_SUSPENDED) &&
                !ctx->headless &&
                strcmp(ctx->app_name, "system_desktop") != 0 &&
                strcmp(ctx->app_name, "system_overlay") != 0 &&
                ctx->z_order > max_z) {
                max_z = ctx->z_order;
            }
        }
    }

    // Set target to front
    uint8_t old_z = target_ctx->z_order;
    target_ctx->z_order = max_z + 1;

    FMRB_LOGI(TAG, "Brought '%s' (PID %d) to front: Z %d -> %d",
              target_ctx->app_name, pid, old_z, target_ctx->z_order);

    // Send SET_WINDOW_ORDER command to Host
    fmrb_link_graphics_set_window_order_t cmd = {
        .canvas_id = target_ctx->canvas_id,
        .z_order = (int16_t)target_ctx->z_order
    };

    fmrb_err_t ret = fmrb_transport_send(
        FMRB_LINK_TYPE_GRAPHICS,
        FMRB_LINK_GFX_SET_WINDOW_ORDER,
        (const uint8_t*)&cmd,
        sizeof(cmd),
        FMRB_TRANSPORT_TIMEOUT_DEFAULT
    );

    if (ret != FMRB_OK) {
        FMRB_LOGW(TAG, "Failed to send SET_WINDOW_ORDER to Host: %d", ret);
    }

    fmrb_semaphore_give(g_ctx_lock);
    return FMRB_OK;
}

/**
 * Update window position for drag and drop
 * System/gui_app cannot be moved
 */
fmrb_err_t fmrb_app_update_window_position(uint8_t pid, uint16_t x, uint16_t y) {
    if (pid >= FMRB_MAX_APPS) {
        return FMRB_ERR_INVALID_PARAM;
    }

    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);

    fmrb_app_task_context_t* ctx = &g_ctx_pool[pid];

    // Check if target app exists and has a window
    if (ctx->state != PROC_STATE_RUNNING && ctx->state != PROC_STATE_SUSPENDED) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_STATE;
    }

    if (ctx->headless) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_PARAM;
    }

    // system_gui cannot be moved
    if (strcmp(ctx->app_name, "system_desktop") == 0) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_PARAM;
    }

    // Update position
    ctx->window_pos_x = x;
    ctx->window_pos_y = y;
    g_window_gen++;

    // Send PRESENT command to Host to reflect new position immediately.
    // Not fmrb_gfx_submit(): this runs on the kernel task on behalf of another
    // app and holds g_ctx_lock, so it must not block on the app flow-control
    // semaphore, and the message comes from the kernel rather than the app.
    gfx_cmd_t cmd;
    fmrb_gfx_cmd_present(&cmd, ctx->canvas_id, (int16_t)x, (int16_t)y,
                         0xFF);  // 0xFF = no transparency

    fmrb_msg_t msg = {
        .type = FMRB_MSG_TYPE_APP_GFX,
        .src_pid = PROC_ID_KERNEL,
        .size = sizeof(gfx_cmd_t)
    };
    memcpy(msg.data, &cmd, sizeof(gfx_cmd_t));

    fmrb_err_t ret = fmrb_msg_send(PROC_ID_HOST, &msg, 100);

    if (ret != FMRB_OK) {
        FMRB_LOGW(TAG, "Failed to send PRESENT command to Host: %d", ret);
    }

    fmrb_semaphore_give(g_ctx_lock);
    return FMRB_OK;
}

uint32_t fmrb_app_window_list_gen(void) {
    return g_window_gen;
}

void fmrb_app_window_moved(void) {
    g_window_gen++;
}

// Size of one entry of a hit shape, header and mask rows, or 0 when it is
// malformed or runs past the end (see fmrb_app.h).
static size_t hit_entry_size(const uint8_t *p, size_t remain) {
    if (remain < FMRB_HIT_ENTRY_HDR) return 0;
    uint8_t kind = p[0] & (uint8_t)~FMRB_HIT_HIDDEN;
    if (kind == FMRB_HIT_KIND_RECT) return FMRB_HIT_ENTRY_HDR;
    if (kind != FMRB_HIT_KIND_MASK || p[1] == 0) return 0;
    uint16_t w = (uint16_t)(p[6] | (p[7] << 8));
    uint16_t h = (uint16_t)(p[8] | (p[9] << 8));
    size_t size = FMRB_HIT_ENTRY_HDR + (size_t)h * (size_t)((w + 7) / 8);
    return size <= remain ? size : 0;
}

static bool hit_entry_contains(const uint8_t *p, int32_t x, int32_t y) {
    if (p[0] & FMRB_HIT_HIDDEN) return false;
    int32_t ex = (int16_t)(p[2] | (p[3] << 8));
    int32_t ey = (int16_t)(p[4] | (p[5] << 8));
    int32_t w = (uint16_t)(p[6] | (p[7] << 8));
    int32_t h = (uint16_t)(p[8] | (p[9] << 8));
    if (x < ex || y < ey) return false;
    if ((p[0] & (uint8_t)~FMRB_HIT_HIDDEN) == FMRB_HIT_KIND_RECT) {
        return x < ex + w && y < ey + h;
    }
    int32_t cx = (x - ex) / p[1];
    int32_t cy = (y - ey) / p[1];
    if (cx >= w || cy >= h) return false;
    const uint8_t *row = p + FMRB_HIT_ENTRY_HDR + (size_t)cy * (size_t)((w + 7) / 8);
    return (row[cx >> 3] & (0x80 >> (cx & 7))) != 0;
}

fmrb_err_t fmrb_app_set_hit_shape(uint8_t pid, const uint8_t *data, size_t len) {
    if (pid >= FMRB_MAX_APPS || len > FMRB_HIT_SHAPE_MAX || (len > 0 && !data)) {
        return FMRB_ERR_INVALID_PARAM;
    }
    size_t off = 0;
    while (off < len) {
        size_t n = hit_entry_size(data + off, len - off);
        if (n == 0) return FMRB_ERR_INVALID_PARAM;
        off += n;
    }
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    if (len > 0) memcpy(g_hit_shape[pid], data, len);
    g_hit_shape_len[pid] = (uint16_t)len;
    fmrb_semaphore_give(g_ctx_lock);
    return FMRB_OK;
}

bool fmrb_app_hit_shape_place_sprite(uint8_t pid, uint16_t sprite_id,
                                     int16_t x, int16_t y, bool visible) {
    if (pid >= FMRB_MAX_APPS || sprite_id == 0) return false;
    bool found = false;
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    uint8_t *base = g_hit_shape[pid];
    size_t len = g_hit_shape_len[pid];
    size_t off = 0;
    while (off < len) {
        uint8_t *p = base + off;
        size_t n = hit_entry_size(p, len - off);
        if (n == 0) break;  // validated when set; never happens
        if ((uint16_t)(p[10] | (p[11] << 8)) == sprite_id) {
            p[2] = (uint8_t)(x & 0xFF);
            p[3] = (uint8_t)((x >> 8) & 0xFF);
            p[4] = (uint8_t)(y & 0xFF);
            p[5] = (uint8_t)((y >> 8) & 0xFF);
            p[0] = visible ? (uint8_t)(p[0] & (uint8_t)~FMRB_HIT_HIDDEN)
                           : (uint8_t)(p[0] | FMRB_HIT_HIDDEN);
            found = true;
        }
        off += n;
    }
    fmrb_semaphore_give(g_ctx_lock);
    return found;
}

bool fmrb_app_window_hit_at(uint8_t pid, int16_t x, int16_t y) {
    if (pid >= FMRB_MAX_APPS) return true;
    bool hit = true;
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    const fmrb_app_task_context_t *ctx = &g_ctx_pool[pid];
    size_t len = g_hit_shape_len[pid];
    if (ctx->frameless && !ctx->fullscreen && len > 0) {
        hit = false;
        const uint8_t *base = g_hit_shape[pid];
        size_t off = 0;
        while (off < len && !hit) {
            size_t n = hit_entry_size(base + off, len - off);
            if (n == 0) break;
            hit = hit_entry_contains(base + off, x, y);
            off += n;
        }
    }
    fmrb_semaphore_give(g_ctx_lock);
    return hit;
}

/**
 * Update window size for resize operation
 * System/gui_app cannot be resized
 * Minimum size constraints: 64x64 pixels
 */
fmrb_err_t fmrb_app_update_window_size(uint8_t pid, uint16_t width, uint16_t height) {
    if (pid >= FMRB_MAX_APPS) {
        return FMRB_ERR_INVALID_PARAM;
    }

    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);

    fmrb_app_task_context_t* ctx = &g_ctx_pool[pid];

    // Check if target app exists and has a window
    if (ctx->state != PROC_STATE_RUNNING && ctx->state != PROC_STATE_SUSPENDED) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_STATE;
    }

    if (ctx->headless) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_PARAM;
    }

    // Only resizable windows can be resized
    if (!ctx->resizable) {
        fmrb_semaphore_give(g_ctx_lock);
        FMRB_LOGW(TAG, "Window '%s' is not resizable", ctx->app_name);
        return FMRB_ERR_NOT_SUPPORTED;
    }

    // Apply per-app minimum size (fallback: global 64x64)
    uint16_t min_w = ctx->min_window_width  > 0 ? ctx->min_window_width  : 64;
    uint16_t min_h = ctx->min_window_height > 0 ? ctx->min_window_height : 64;
    if (width  < min_w) width  = min_w;
    if (height < min_h) height = min_h;

    // Update size
    ctx->window_width = width;
    ctx->window_height = height;

    FMRB_LOGD(TAG, "Window '%s' (PID %d) resized to %dx%d",
              ctx->app_name, pid, width, height);

    // Send UPDATE_WINDOW command to Host to update canvas active size
    fmrb_link_graphics_update_window_t update_cmd = {
        .canvas_id = ctx->canvas_id,
        .x = (int32_t)ctx->window_pos_x,
        .y = (int32_t)ctx->window_pos_y,
        .width = (int32_t)width,
        .height = (int32_t)height
    };

    fmrb_err_t ret = fmrb_transport_send(
        FMRB_LINK_TYPE_GRAPHICS,
        FMRB_LINK_GFX_UPDATE_WINDOW,
        (const uint8_t*)&update_cmd,
        sizeof(update_cmd),
        FMRB_TRANSPORT_TIMEOUT_DEFAULT
    );

    if (ret != FMRB_OK) {
        FMRB_LOGW(TAG, "Failed to send UPDATE_WINDOW command to Host: %d", ret);
    }

    // Send resize event message to app (APP_CONTROL message)
    // Format: msgpack {"cmd": "resize", "width": xxx, "height": yyy}
    fmrb_msg_t resize_msg = {
        .type = FMRB_MSG_TYPE_APP_CONTROL,
        .src_pid = PROC_ID_KERNEL,
        .size = 0
    };

    // Create msgpack data manually
    uint8_t* data = resize_msg.data;
    size_t pos = 0;

    // Map with 3 elements (fixmap | 3 = 0x83)
    data[pos++] = 0x83;

    // Key: "cmd" (fixstr | 3 = 0xA3)
    data[pos++] = 0xA3;
    data[pos++] = 'c'; data[pos++] = 'm'; data[pos++] = 'd';

    // Value: "resize" (fixstr | 6 = 0xA6)
    data[pos++] = 0xA6;
    data[pos++] = 'r'; data[pos++] = 'e'; data[pos++] = 's';
    data[pos++] = 'i'; data[pos++] = 'z'; data[pos++] = 'e';

    // Key: "width" (fixstr | 5 = 0xA5)
    data[pos++] = 0xA5;
    data[pos++] = 'w'; data[pos++] = 'i'; data[pos++] = 'd';
    data[pos++] = 't'; data[pos++] = 'h';

    // Value: width (uint16)
    data[pos++] = 0xCD;  // uint16
    data[pos++] = (width >> 8) & 0xFF;
    data[pos++] = width & 0xFF;

    // Key: "height" (fixstr | 6 = 0xA6)
    data[pos++] = 0xA6;
    data[pos++] = 'h'; data[pos++] = 'e'; data[pos++] = 'i';
    data[pos++] = 'g'; data[pos++] = 'h'; data[pos++] = 't';

    // Value: height (uint16)
    data[pos++] = 0xCD;  // uint16
    data[pos++] = (height >> 8) & 0xFF;
    data[pos++] = height & 0xFF;

    resize_msg.size = pos;

    ret = fmrb_msg_send(pid, &resize_msg, 100);
    if (ret != FMRB_OK) {
        FMRB_LOGW(TAG, "Failed to send resize event to app PID %d: %d", pid, ret);
    } else {
        FMRB_LOGD(TAG, "Resize event sent to app PID %d", pid);
    }

    fmrb_semaphore_give(g_ctx_lock);
    return FMRB_OK;
}

/**
 * Switch a running app between windowed and fullscreen.
 *
 * The window mode used to be fixed at spawn time, so "open the editor in a
 * window and press F11" meant respawning it and losing the buffer. This keeps
 * the same VM: only the context flags, the window geometry and the canvas's
 * active area change, and the app is told so it can re-derive its layout.
 *
 * Unlike fmrb_app_update_window_size this does not require a resizable window --
 * going fullscreen is not the user dragging a corner, and an app that is
 * fullscreen-only in its window mode still has to be able to come back.
 *
 * fullscreen_switchable follows the flag: an app that asked for fullscreen at
 * runtime can always be asked to leave it again (Ctrl+Tab park).
 */
fmrb_err_t fmrb_app_set_fullscreen(uint8_t pid, bool on, uint16_t width, uint16_t height)
{
    if (pid >= FMRB_MAX_APPS) {
        return FMRB_ERR_INVALID_PARAM;
    }

    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);

    fmrb_app_task_context_t* ctx = &g_ctx_pool[pid];
    if (ctx->state != PROC_STATE_RUNNING && ctx->state != PROC_STATE_SUSPENDED) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_STATE;
    }
    if (ctx->headless) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_PARAM;
    }

    ctx->fullscreen = on;
    ctx->fullscreen_switchable = on;
    ctx->window_width = width;
    ctx->window_height = height;
    if (on) {
        ctx->window_pos_x = 0;
        ctx->window_pos_y = 0;
    }

    fmrb_link_graphics_update_window_t update_cmd = {
        .canvas_id = ctx->canvas_id,
        .x = (int32_t)ctx->window_pos_x,
        .y = (int32_t)ctx->window_pos_y,
        .width = (int32_t)width,
        .height = (int32_t)height
    };
    const char* name = ctx->app_name;

    fmrb_err_t ret = fmrb_transport_send(
        FMRB_LINK_TYPE_GRAPHICS,
        FMRB_LINK_GFX_UPDATE_WINDOW,
        (const uint8_t*)&update_cmd,
        sizeof(update_cmd),
        FMRB_TRANSPORT_TIMEOUT_DEFAULT
    );
    if (ret != FMRB_OK) {
        FMRB_LOGW(TAG, "Failed to send UPDATE_WINDOW command to Host: %d", ret);
    }

    // msgpack {"cmd":"resize","width":w,"height":h,"fullscreen":bool}. The app's
    // message loop keys the user-area geometry off that last field, so the frame
    // and the title bar appear and disappear with the mode.
    fmrb_msg_t resize_msg = {
        .type = FMRB_MSG_TYPE_APP_CONTROL,
        .src_pid = PROC_ID_KERNEL,
        .size = 0
    };
    uint8_t* data = resize_msg.data;
    size_t pos = 0;
    data[pos++] = 0x84;  // fixmap 4
    data[pos++] = 0xA3; data[pos++] = 'c'; data[pos++] = 'm'; data[pos++] = 'd';
    data[pos++] = 0xA6;
    data[pos++] = 'r'; data[pos++] = 'e'; data[pos++] = 's';
    data[pos++] = 'i'; data[pos++] = 'z'; data[pos++] = 'e';
    data[pos++] = 0xA5;
    data[pos++] = 'w'; data[pos++] = 'i'; data[pos++] = 'd';
    data[pos++] = 't'; data[pos++] = 'h';
    data[pos++] = 0xCD;
    data[pos++] = (width >> 8) & 0xFF;
    data[pos++] = width & 0xFF;
    data[pos++] = 0xA6;
    data[pos++] = 'h'; data[pos++] = 'e'; data[pos++] = 'i';
    data[pos++] = 'g'; data[pos++] = 'h'; data[pos++] = 't';
    data[pos++] = 0xCD;
    data[pos++] = (height >> 8) & 0xFF;
    data[pos++] = height & 0xFF;
    data[pos++] = 0xAA;  // fixstr 10
    memcpy(&data[pos], "fullscreen", 10); pos += 10;
    data[pos++] = on ? 0xC3 : 0xC2;  // true / false
    resize_msg.size = pos;

    ret = fmrb_msg_send(pid, &resize_msg, 100);
    if (ret != FMRB_OK) {
        FMRB_LOGW(TAG, "Failed to send fullscreen resize to app PID %d: %d", pid, ret);
    }

    FMRB_LOGI(TAG, "Window '%s' (PID %d) %s at %dx%d",
              name, pid, on ? "fullscreen" : "windowed", width, height);

    fmrb_semaphore_give(g_ctx_lock);
    return FMRB_OK;
}

/**
 * SET_SCREEN_MODE for one app's main canvas (see fmrb_app.h). Sent straight
 * on the link, like UPDATE_WINDOW above, so it keeps its place relative to the
 * resize the caller sends next to it.
 */
fmrb_err_t fmrb_app_set_screen_mode(uint8_t pid, uint16_t width, uint16_t height)
{
#if defined(FMRB_HAS_LOCAL_DISPLAY) || defined(FMRB_PLATFORM_HOSTED) || \
    (defined(CONFIG_IDF_TARGET_LINUX) && defined(FMRB_HW_FAMILY_MODERN))
    // The input sources read the screen size from here (touch, USB mouse,
    // remote input), so it follows the request before the display has even
    // switched: the cursor is rescaled at once and the next move lands in the
    // new coordinates. Going back is recorded even when the owner is already
    // gone -- the display returns to the base screen by itself then, and this
    // is the only place that tells the input sources so.
    const bool to_base = (width == 0 || height == 0);
    fmrb_host_set_screen_size(to_base ? 0 : width, to_base ? 0 : height);

    if (pid >= FMRB_MAX_APPS) {
        return FMRB_ERR_INVALID_PARAM;
    }

    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    fmrb_app_task_context_t* ctx = &g_ctx_pool[pid];
    if (ctx->state != PROC_STATE_RUNNING && ctx->state != PROC_STATE_SUSPENDED) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_STATE;
    }
    if (ctx->headless || ctx->canvas_id == 0) {
        fmrb_semaphore_give(g_ctx_lock);
        return FMRB_ERR_INVALID_PARAM;
    }
    fmrb_link_graphics_set_screen_mode_t cmd = {
        .owner_canvas_id = ctx->canvas_id,
        .width = width,
        .height = height,
        .flags = 0
    };
    fmrb_semaphore_give(g_ctx_lock);

    fmrb_err_t ret = fmrb_transport_send(
        FMRB_LINK_TYPE_GRAPHICS,
        FMRB_LINK_GFX_SET_SCREEN_MODE,
        (const uint8_t*)&cmd,
        sizeof(cmd),
        FMRB_TRANSPORT_TIMEOUT_DEFAULT
    );
    if (ret != FMRB_OK) {
        FMRB_LOGW(TAG, "Failed to send SET_SCREEN_MODE: %d", ret);
        return ret;
    }
    FMRB_LOGI(TAG, "Screen mode for PID %d (canvas %u): %ux%u",
              pid, cmd.owner_canvas_id, width, height);
    return FMRB_OK;
#else
    (void)pid; (void)width; (void)height;
    return FMRB_ERR_NOT_SUPPORTED;
#endif
}

bool fmrb_app_screen_mode_size(uint8_t flags, uint16_t *width, uint16_t *height)
{
#if defined(FMRB_HAS_LOCAL_DISPLAY) || defined(FMRB_PLATFORM_HOSTED) || \
    (defined(CONFIG_IDF_TARGET_LINUX) && defined(FMRB_HW_FAMILY_MODERN))
#if defined(CONFIG_IDF_TARGET_LINUX) && !defined(FMRB_PLATFORM_HOSTED)
    // The Modern simulator: graphics-audio draws the screen, and only one
    // that says it knows SET_SCREEN_MODE (its INIT_DISPLAY ACK) can be asked
    // for another screen -- an older one would draw 640x360 canvases past its
    // buffers. Not the hosted builds (browser, native): they define
    // CONFIG_IDF_TARGET_LINUX too, but their screen is display_local, whose
    // INIT_DISPLAY ACK carries no capability byte and which always knows the mode.
    if (!(fmrb_host_display_caps() & FMRB_LINK_DISPLAY_CAP_SCREEN_MODE)) {
        (void)flags; (void)width; (void)height;
        return false;
    }
#endif
    // Not FMRB_HW_FAMILY_MODERN alone: that one is also set for a Linux
    // simulator, which needs the capability check above as well.
    const fmrb_system_config_t *conf = fmrb_kernel_get_config();
    if (conf && conf->display_width == FMRB_MODERN_STD_W &&
        conf->display_height == FMRB_MODERN_STD_H) {
        // The standard screen: an app laid out for 640x360 gets that screen.
        if (flags & FMRB_FULLSCREEN_HIRES) {
            if (width)  *width  = FMRB_MODERN_HIGH_W;
            if (height) *height = FMRB_MODERN_HIGH_H;
            return true;
        }
    }
    // The high-resolution screen (doc/modern_resolution): an app that
    // declares neither 640x360 nor any size was laid out for 426x240, and
    // gets that screen rather than the corner of this one. The other two
    // take this screen as it is, without a mode switch.
    if (fmrb_app_high_screen_switches_down() &&
        (flags & (FMRB_FULLSCREEN_HIRES | FMRB_FULLSCREEN_ANY_SIZE)) == 0) {
        if (width)  *width  = FMRB_MODERN_STD_W;
        if (height) *height = FMRB_MODERN_STD_H;
        return true;
    }
#endif
    (void)flags; (void)width; (void)height;
    return false;
}

bool fmrb_app_high_screen_switches_down(void)
{
    const fmrb_system_config_t *conf = fmrb_kernel_get_config();
    if (conf == NULL || conf->display_width != FMRB_MODERN_HIGH_W ||
        conf->display_height != FMRB_MODERN_HIGH_H) {
        return false;
    }
#if defined(FMRB_MODERN_RESOLUTIONS)
    // Chosen in Config on a Modern board or the Modern simulator.
    return true;
#elif defined(FMRB_PLATFORM_NATIVE)
    // The native machine's fixed 640x360 form (screen.form = "640x360"), as
    // on the P4-Nano (doc/ai_app_dev D2c). Not the compositor's output that
    // happens to come out at 640x360: there a plain fullscreen app keeps
    // Modern's 426x240 by itself, shown alone (fullscreen_w, L9e).
    return fmrb_kernel_native_machine()->fullscreen_w == 0;
#else
    // The browser's 640x360 page, as on the P4-Nano: the page draws the
    // 426x240 frame into the 640x360 box (both 16:9), so only the
    // framebuffer changes.
    return true;
#endif
}

bool fmrb_app_pid_screen_mode_size(uint8_t pid, uint16_t *width, uint16_t *height)
{
    if (pid >= FMRB_MAX_APPS) return false;
    uint8_t flags = 0;
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    const bool found = g_ctx_pool[pid].state != PROC_STATE_FREE;
    if (found) flags = g_ctx_pool[pid].fullscreen_flags;
    fmrb_semaphore_give(g_ctx_lock);
    return found && fmrb_app_screen_mode_size(flags, width, height);
}

void fmrb_app_fullscreen_size_for(uint8_t flags, uint16_t *width, uint16_t *height)
{
    if (fmrb_app_screen_mode_size(flags, width, height)) {
        return;
    }
#if defined(FMRB_PLATFORM_NATIVE)
    // The compositor's screen wider than Modern's (doc/linux_native L9e): a
    // plain fullscreen app keeps Modern's 426x240 (fullscreen_w), and there
    // is no mode to switch to. An app laid out for 640x360 gets that where it
    // fits, and is shown alone at the output's largest whole scale like any
    // fullscreen app smaller than the screen; one that also lays itself out
    // at any size takes the whole screen.
    const fmrb_native_machine_conf_t *m = fmrb_kernel_native_machine();
    const fmrb_system_config_t *conf = fmrb_kernel_get_config();
    if ((flags & FMRB_FULLSCREEN_HIRES) && m->fullscreen_w > 0 && conf != NULL) {
        uint16_t sw = (uint16_t)(conf->display_width - conf->display_margin_x);
        uint16_t sh = (uint16_t)(conf->display_height - conf->display_margin_y);
        if (flags & FMRB_FULLSCREEN_ANY_SIZE) {
            *width = sw;
            *height = sh;
            return;
        }
        if (sw >= 640 && sh >= 360) {
            *width = 640;
            *height = 360;
            return;
        }
    }
#endif
    fmrb_kernel_fullscreen_size(width, height);
}

bool fmrb_app_canvas_fullscreen(uint16_t canvas_id)
{
    if (canvas_id == 0) return false;
    // Without the lock: asked by the display task with every frame, and a
    // task waiting on the display may hold it. A slot changing meanwhile
    // gives the old answer or the new one, either of them right for a frame.
    for (int i = 0; i < FMRB_MAX_APPS; i++) {
        const volatile fmrb_app_task_context_t *ctx = &g_ctx_pool[i];
        if (ctx->state != PROC_STATE_FREE && ctx->canvas_id == canvas_id) return ctx->fullscreen;
    }
    return false;
}

bool fmrb_app_canvas_extra_of(uint16_t main_canvas_id, uint16_t canvas_id)
{
    if (main_canvas_id == 0 || canvas_id == 0) return false;
    // Without the lock, for the same reason as fmrb_app_canvas_fullscreen.
    for (int i = 0; i < FMRB_MAX_APPS; i++) {
        const volatile fmrb_app_task_context_t *ctx = &g_ctx_pool[i];
        if (ctx->state == PROC_STATE_FREE || ctx->canvas_id != main_canvas_id) continue;
        for (int k = 0; k < FMRB_APP_MAX_EXTRA_CANVAS; k++) {
            if (ctx->extra_canvas_ids[k] == canvas_id) return true;
        }
        return false;
    }
    return false;
}

bool fmrb_app_fullscreen_size(uint8_t pid, uint16_t *width, uint16_t *height)
{
    uint8_t flags = 0;
    bool found = false;
    if (pid < FMRB_MAX_APPS) {
        fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
        if (g_ctx_pool[pid].state != PROC_STATE_FREE) {
            flags = g_ctx_pool[pid].fullscreen_flags;
            found = true;
        }
        fmrb_semaphore_give(g_ctx_lock);
    }
    fmrb_app_fullscreen_size_for(flags, width, height);
    return found;
}

/* ---------------------------------------------------------------------------
 * Audio note messages
 *
 * Lives here rather than in a language binding because every guest VM needs
 * it: the Ruby binding, the MIDI scheduler and the Python binding all send
 * notes, and they must send the same bytes.
 * ------------------------------------------------------------------------ */

//
// note_on and note_off are the only audio messages that get sent in a stream:
// a MIDI song sends one every few milliseconds. Going through a Ruby Hash and
// MessagePack.pack costs three objects per note, and on the device one
// collection stops the app for 100-205 ms, which is audible
// (doc/midi/report/p6.md 10). Built here instead, a note allocates nothing.
//
// The bytes are exactly what MessagePack.pack writes for
//   { cmd: :note_on, ch: c, freq: f, vol: v, duty: d, sweep: s }
// -- same map, same key order, same integer widths -- because the kernel
// unpacks them in audio_handler.rb and must not be able to tell the
// difference. FmrbApp#_audio_note_bytes exists so that equality can be
// checked from Ruby rather than by reading this code
// (flash/app/debug/midi_bench.app.rb does it).

// One integer, in the width msgpack-c's msgpack_pack_int64 would choose.
// Choosing a wider encoding would still decode correctly but would no longer
// be byte-identical, which is the property the check above relies on.
static size_t audio_pack_int(uint8_t *buf, int32_t v)
{
    if (v < -32) {
        if (v < INT32_MIN) {
            buf[0] = 0xd3;
            for (int i = 0; i < 8; i++) buf[8 - i] = (uint8_t)((uint64_t)v >> (i * 8));
            return 9;
        }
        if (v < INT16_MIN) {
            buf[0] = 0xd2;
            for (int i = 0; i < 4; i++) buf[4 - i] = (uint8_t)((uint32_t)v >> (i * 8));
            return 5;
        }
        if (v < INT8_MIN) {
            buf[0] = 0xd1;
            buf[1] = (uint8_t)((uint16_t)v >> 8);
            buf[2] = (uint8_t)v;
            return 3;
        }
        buf[0] = 0xd0;
        buf[1] = (uint8_t)v;
        return 2;
    }
    if (v < 128) {         // positive fixint
        buf[0] = (uint8_t)v;
        return 1;
    }
    if (v < 256) {
        buf[0] = 0xcc;
        buf[1] = (uint8_t)v;
        return 2;
    }
    if (v < 65536) {
        buf[0] = 0xcd;
        buf[1] = (uint8_t)(v >> 8);
        buf[2] = (uint8_t)v;
        return 3;
    }
    if (v <= UINT32_MAX) {
        buf[0] = 0xce;
        for (int i = 0; i < 4; i++) buf[4 - i] = (uint8_t)((uint32_t)v >> (i * 8));
        return 5;
    }
    buf[0] = 0xcf;
    for (int i = 0; i < 8; i++) buf[8 - i] = (uint8_t)((uint64_t)v >> (i * 8));
    return 9;
}

// A string shorter than 32 bytes: fixstr, which is what every key here is.
static size_t audio_pack_str(uint8_t *buf, const char *s)
{
    size_t len = strlen(s);
    buf[0] = (uint8_t)(0xa0 | len);
    memcpy(buf + 1, s, len);
    return len + 1;
}

// Longest possible: six pairs of a five-byte key and a nine-byte integer.


size_t fmrb_app_build_audio_note_msg(uint8_t *buf, bool on, int32_t ch,
                                     int32_t freq, int32_t vol, int32_t duty,
                                     int32_t sweep)
{
    size_t n = 0;

    buf[n++] = on ? 0x86 : 0x82; // fixmap with six or two pairs
    n += audio_pack_str(buf + n, "cmd");
    n += audio_pack_str(buf + n, on ? "note_on" : "note_off");
    n += audio_pack_str(buf + n, "ch");
    n += audio_pack_int(buf + n, ch);
    if (on) {
        n += audio_pack_str(buf + n, "freq");
        n += audio_pack_int(buf + n, freq);
        n += audio_pack_str(buf + n, "vol");
        n += audio_pack_int(buf + n, vol);
        n += audio_pack_str(buf + n, "duty");
        n += audio_pack_int(buf + n, duty);
        n += audio_pack_str(buf + n, "sweep");
        n += audio_pack_int(buf + n, sweep);
    }
    return n;
}

// Ask the audio side where the NSF is (FMRB_AUDIO_CMD_NSF_STATUS,
// doc/nsf_player_v2). Declared in include/picoruby_fmrb_app.h. A direct sync
// round trip on the link, like the image queries in ports/esp32/gfx.c: it
// does not queue behind the kernel, so the answer can still be about the song
// before a play the app has just sent; status->gen tells them apart.
int fmrb_app_audio_nsf_status(fmrb_app_nsf_status_t *status, unsigned int timeout_ms)
{
    uint8_t cmd = FMRB_AUDIO_CMD_NSF_STATUS;
    fmrb_audio_nsf_status_t st;
    uint32_t len = sizeof(st);
    memset(&st, 0, sizeof(st));
    fmrb_err_t ret = fmrb_transport_send_sync(FMRB_LINK_TYPE_AUDIO, 0, &cmd, 1,
                                              (uint8_t *)&st, &len, timeout_ms);
    if (ret != FMRB_OK) return (int)ret;
    if (len < sizeof(st)) return (int)FMRB_ERR_FAILED;  // an older backend
    status->state = st.state;
    status->reason = st.reason;
    status->track = st.track;
    status->laps = st.laps;
    status->gen = st.gen;
    status->period_frames = st.period_frames;
    status->frames = st.frames;
    return FMRB_OK;
}

// Build and send one note message on behalf of src_pid. Declared in
// include/picoruby_fmrb_app.h: the MIDI scheduler fires notes from a timer,
// so this has to work outside the VM. Nothing here is mruby, and the send is
// non-blocking, so it is safe from any task context.
int fmrb_app_send_audio_note(int src_pid, bool on, int channel, int freq,
                             int volume, int duty, int sweep,
                             unsigned int timeout_ms)
{
    fmrb_msg_t msg = {
        .type = FMRB_MSG_TYPE_APP_AUDIO,
        .src_pid = (fmrb_proc_id_t)src_pid,
        .size = 0,
    };
    msg.size = (uint32_t)fmrb_app_build_audio_note_msg(msg.data, on, channel, freq,
                                              volume, duty, sweep);
    return (int)fmrb_msg_send(PROC_ID_KERNEL, &msg, timeout_ms);
}
