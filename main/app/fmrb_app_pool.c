// The app context pool: the slots, their state machine and generation
// counters and the queries that walk the pool (ps, VM pools).

#include "fmrb_app_internal.h"

static const char *TAG = "fmrb_app";


// ============================================================================
// Global state (zero-initialized at boot)
// ============================================================================

// Fixed-size context pool (PSRAM - no DMA dependency)
FMRB_EXT_RAM_BSS_ATTR fmrb_app_task_context_t g_ctx_pool[FMRB_MAX_APPS];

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
fmrb_semaphore_t g_ctx_lock = NULL;

// Bumped on every process state transition. UI polls (taskbar) read it via
// FmrbApp.ps_gen to skip the allocating FmrbApp.ps call while nothing changed.
volatile uint32_t g_proc_generation = 0;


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
const char* state_str(fmrb_proc_state_t state) {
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
bool transition_state(fmrb_app_task_context_t* ctx, fmrb_proc_state_t new_state) {
    if (!is_valid_transition(ctx->state, new_state)) {
        FMRB_LOGW(TAG, "[%s gen=%u] Invalid transition %s -> %s",
                 ctx->app_name, ctx->gen, state_str(ctx->state), state_str(new_state));
        return false;
    }

    FMRB_LOGI(TAG, "[%s gen=%u] State: %s -> %s",
             ctx->app_name, ctx->gen, state_str(ctx->state), state_str(new_state));
    ctx->state = new_state;
    g_proc_generation++;
    // A user app's pool is held for as long as its slot is not FREE
    // (fmrb_app.c, user_pool_busy); a paged pool's pages go back to the arena
    // with the slot.
    if (new_state == PROC_STATE_FREE && ctx->type == APP_TYPE_USER_APP) {
        fmrb_mempool_release(ctx->mempool_id);
    }
    return true;
}

uint32_t fmrb_app_proc_generation(void)
{
    return g_proc_generation;
}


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
        int pages;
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
        // Pages of a paged app pool (doc/vm_mem_pages): Total above is
        // their sum, grown pages included. 0 for a pool that is not paged.
        rows[count].pages = fmrb_mempool_page_count(ctx->mempool_id);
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
    fmrb_task_delay_ms(FMRB_DUMP_LINE_INTERVAL_MS);
    FMRB_LOGI(TAG, "%-16s %4s %8s %8s %8s %8s %8s %5s %6s %5s",
              "Name", "VM", "Used", "Free", "Total", "Peak", "Largest", "Frag", "ExcHW", "Pages");
    fmrb_task_delay_ms(FMRB_DUMP_LINE_INTERVAL_MS);
    for (int i = 0; i < count; i++) {
        char pages[8] = "-";
        if (rows[i].pages > 0) {
            fmrb_snprintf(pages, sizeof(pages), "%d", rows[i].pages);
        }
        FMRB_LOGI(TAG, "%-16s %4s %8u %8u %8u %8u %8u %4d%% %6s %5s",
                  rows[i].name, rows[i].vm,
                  rows[i].used, rows[i].free_bytes, rows[i].total,
                  rows[i].peak, rows[i].largest, rows[i].frag,
                  rows[i].exc_hw, pages);
        fmrb_task_delay_ms(FMRB_DUMP_LINE_INTERVAL_MS);
    }
    FMRB_LOGI(TAG, "----------------");
    fmrb_task_delay_ms(FMRB_DUMP_LINE_INTERVAL_MS);
#ifdef FMRB_MEM_PAGED_APP_POOLS
    int pages_used = 0, pages_total = 0;
    fmrb_mempool_page_usage(&pages_used, &pages_total);
    FMRB_LOGI(TAG, "App pages: %d of %d in use (%d KB each)", pages_used, pages_total,
              (int)(FMRB_MEM_PAGE_SIZE / 1024));
    fmrb_task_delay_ms(FMRB_DUMP_LINE_INTERVAL_MS);
#endif
#ifdef FMRB_HAVE_WASM
    /* The wasm runtime's shared pool and each wasm app's linear memory are
       not in the VM pools above. */
    fmrb_wasm_dump_stats();
    fmrb_task_delay_ms(FMRB_DUMP_LINE_INTERVAL_MS);
#endif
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

bool fmrb_app_usage(int32_t id, uint32_t gen, fmrb_app_usage_t *out)
{
    if (!out || id < 0 || id >= FMRB_MAX_APPS) return false;
    memset(out, 0, sizeof(*out));
    fmrb_semaphore_take(g_ctx_lock, FMRB_TICK_MAX);
    fmrb_app_task_context_t *ctx = &g_ctx_pool[id];
    bool ok = ctx->state != PROC_STATE_FREE && ctx->gen == gen;
    if (ok) {
        // The same pools fmrb_app_dump_vm_pools reads: an mruby VM or a
        // Spinel instance on estalloc. The other engines keep no peak.
        if (ctx->est && (ctx->vm_type == FMRB_VM_TYPE_MRUBY ||
                         ctx->vm_type == FMRB_VM_TYPE_NATIVE)) {
            size_t peak = 0, largest = 0, last_fail = 0, fails = 0;
            if (mrb_get_estalloc_usage(ctx->est, &peak, &largest, &last_fail, &fails) == 0) {
                out->mem_peak = peak;
                out->mem_largest = largest;
            }
        }
        for (int i = 0; i < FMRB_APP_EXTRA_CANVAS_SLOTS; i++) {
            if (ctx->extra_canvas_ids[i] != 0) out->extra_canvases++;
        }
    }
    fmrb_semaphore_give(g_ctx_lock);
    return ok;
}

const char *fmrb_vm_type_name(fmrb_vm_type_t t)
{
    switch (t) {
    case FMRB_VM_TYPE_MRUBY:       return "mruby";
    case FMRB_VM_TYPE_LUA:         return "lua";
    case FMRB_VM_TYPE_BASIC:       return "basic";
    case FMRB_VM_TYPE_NATIVE:      return "spinel";
    case FMRB_VM_TYPE_MICROPYTHON: return "micropython";
    case FMRB_VM_TYPE_WASM:        return "wasm";
    default:                       return "unknown";
    }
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

bool fmrb_app_any_user_app(void)
{
    for (int i = PROC_ID_USER_APP0; i < PROC_ID_USER_APP_END; i++) {
        if (g_ctx_pool[i].state != PROC_STATE_FREE) return true;
    }
    return false;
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

