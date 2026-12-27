// The app framework's public API: init, spawn (and the pool slot it takes),
// kill, reap, stop, suspend, resume and the full-collection requests.

#include "fmrb_app_internal.h"
#include "fmrb_app_native.h"
#include "fmrb_nlib_loader.h"
#include "fmrb_camera.h"
#include "fmrb_compile_stack.h"

static const char *TAG = "fmrb_app";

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

    // A user app's pool goes with its slot (see user_pool_busy); a paged one
    // hands its pages back to the arena here.
    if (ctx->state != PROC_STATE_FREE && ctx->type == APP_TYPE_USER_APP) {
        fmrb_mempool_release(ctx->mempool_id);
    }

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
    // The TLSF pools of the Lua, BASIC, MicroPython and wasm apps take their
    // pages through this lock too.
    fmrb_app_grow_init();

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
        // Memory behind the pool, under the same lock: a paged pool takes
        // its pages from the arena here and gives them back when a slot goes
        // FREE (fmrb_mempool_release), both under g_ctx_lock. The later
        // ordinary pools of the other builds come from PSRAM on first use, so
        // this is also where a machine without the PSRAM to spare says no;
        // the slot is still FREE, so there is nothing to unwind.
        if (!fmrb_mempool_reserve(pool)) {
            fmrb_semaphore_give(g_ctx_lock);
            FMRB_LOGE(TAG, "[%s] No PSRAM for pool %d", attr->name, pool);
            return FMRB_ERR_NO_MEMORY;
        }
        // The app's own page limit (.app.toml max_pages, or none with
        // unlimited_memory), held with the pool's pages and cleared when
        // they go back.
        fmrb_mempool_set_page_limit(pool, attr->unlimited_memory ? FMRB_MEM_PAGES_UNLIMITED
                                                                 : attr->max_pages);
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
    ctx->grow_wait_ptr = NULL;
    ctx->grow_wait_size = 0;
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
                // The pool was picked, and its memory reserved, with the slot
                // above.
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
    ctx->cursor_hidden = false;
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
#ifndef FMRB_NO_OTHER_LANGS
                fmrb_lua_close(ctx->lua);
#endif
                ctx->lua = NULL;
            }
            break;
        case FMRB_VM_TYPE_BASIC:
            if (ctx->basic) {
#ifndef FMRB_NO_OTHER_LANGS
                fmrb_basic_close(ctx->basic);
#endif
                ctx->basic = NULL;
            }
            break;
        case FMRB_VM_TYPE_MICROPYTHON:
            if (ctx->mp_active) {
#ifndef FMRB_NO_OTHER_LANGS
                fmrb_mp_close(ctx);
#endif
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
 * Mirrors the app_task_main cleanup block. The VM heap lives in the memory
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
    fmrb_app_script_free(ctx);  // after the VM: its irep may point into the text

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

// No bound, like the file lock's: a compile always ends.
static void hold_compile_stack(const fmrb_app_task_context_t *ctx, uint32_t gen) {
    uint32_t wait_ms = 0;
    while (!fmrb_compile_stack_hold(KILL_FILE_WAIT_LOG_MS)) {
        wait_ms += KILL_FILE_WAIT_LOG_MS;
        FMRB_LOGW(TAG, "[%s gen=%u] Waiting for a compile to end (%ums)",
                  ctx->app_name, gen, wait_ms);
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
    uint32_t compiling = 0;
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
        if (state != PROC_STATE_STOPPING && fmrb_compile_stack_used_by(task)) {
            // Compiling Ruby, which does not look at should_exit. It ends in
            // a moment, and the app then answers by itself: its second starts
            // there. Bounded, should an app do nothing but compile.
            if (compiling < KILL_SYNC_WAIT_MS) {
                compiling += KILL_POLL_MS;
                waited = 0;
            }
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
        // A compile it is in ends first, before anything else is locked: it
        // would keep every task's file access waiting. (Held for good below.)
        hold_compile_stack(ctx, gen);
        fmrb_compile_stack_release(NULL);
        // The file HAL lock is held across the delete, not just touched: a
        // file operation is not a short window (a File#write can run for tens
        // of seconds on flash) and the app goes straight into the next one.
        // Inside it the app also holds the filesystem's own mutex (LittleFS),
        // so deleting it there left every later file access, from any task,
        // waiting forever (doc/fs_kill_hang). Holding the lock, the app is
        // either outside every file operation or waiting for this lock, and
        // both are safe to delete. No bound: the operation always ends unless
        // the filesystem itself is dead, and deleting would not help then.
        // A camera call the app is in ends first (it may be inside a driver or
        // have a bus's mutex), and it starts no other. Before the locks below:
        // such a call takes time, and none of them. Not a lock: it is this
        // task alone that is held back.
        fmrb_camera_hold(task);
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
        // The compile stack's lock is of the same kind: lost, no app could
        // compile Ruby again, and the stack bounds of a task deleted on that
        // stack are not its own.
        //
        // Order: file, compile stack, registry, MicroPython, released in
        // reverse. Only this path nests them. Elsewhere none of them is taken
        // while another is held (the registry and MicroPython windows take no
        // lock and touch no file, a compile works on text in memory, and no
        // file operation sends a message, compiles or touches the Python
        // instance), so this order cannot meet an opposite one.
        hold_compile_stack(ctx, gen);
        const bool registry_taken = fmrb_msg_registry_lock();
#ifndef FMRB_NO_OTHER_LANGS
        const bool mp_taken = fmrb_mp_lock();
#endif
#ifdef FMRB_PICO_AOT
        // Not a lock: a flag that the compile of machine code looks at
        fmrb_app_native_hold(ctx);
#endif
        // The table of loaded C libraries, for the few instructions a task
        // has it; what the app had open goes back in destroy_vm.
        fmrb_nlib_hold();
        fmrb_task_delete(task);
        fmrb_nlib_release();
#ifndef FMRB_NO_OTHER_LANGS
        fmrb_mp_unlock(mp_taken);
#endif
        fmrb_msg_registry_unlock(registry_taken);
        fmrb_compile_stack_release((void *)task);
        // Still under the file lock, so no new task can have opened a file
        // under this (now freed) handle yet.
        const size_t closed = fmrb_hal_file_close_owned_locked(task);
        fmrb_hal_file_unlock();
        // Its camera, with none of the locks held (the close waits for a bus).
        // Before unhold: a new task may be given the deleted one's handle, and
        // must not open the camera until this is over.
        fmrb_camera_release_owner(task);
        fmrb_camera_unhold();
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

    fmrb_app_sync_cursor();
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
    uint16_t extra_ids[FMRB_APP_EXTRA_CANVAS_SLOTS];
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
            for (int i = 0; i < FMRB_APP_EXTRA_CANVAS_SLOTS; i++) {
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
        fmrb_app_sync_cursor();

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
    uint16_t extra_ids[FMRB_APP_EXTRA_CANVAS_SLOTS];
    memcpy(extra_ids, ctx->extra_canvas_ids, sizeof(extra_ids));
    // The ones the app hid itself stay hidden (FmrbGfx#set_visible).
    uint8_t extra_hidden = ctx->extra_canvas_hidden;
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
            for (int i = 0; i < FMRB_APP_EXTRA_CANVAS_SLOTS; i++) {
                if (extra_ids[i] == 0 || (extra_hidden & (1u << i))) continue;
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
        fmrb_app_sync_cursor();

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
