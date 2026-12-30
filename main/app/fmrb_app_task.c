// The app task: its main loop, loading and running the program in each
// runtime (mruby, Lua, MicroPython, BASIC, native) and tearing the VM down.

#include "fmrb_app_internal.h"
#include "fmrb_app_native.h"
#include "fmrb_nlib_loader.h"
#include "fmrb_camera.h"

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


// ============================================================================

// What follows every mruby app file (see report_autostart_refusal).
// load_script_file leaves room for it after the file.
#define AUTOSTART_CALL \
    "\n(__fmrb_app = FmrbApp._app_to_start).is_a?(Class) ? __fmrb_app.new.start : __fmrb_app\n"

// The text an app was loaded from, in the system pool: kept here too, because
// a forced kill has to give it back from another task (fmrb_app_script_free).
FMRB_EXT_RAM_BSS_ATTR static char *s_script[FMRB_MAX_APPS];

static char *script_alloc(size_t size) {
    char *p = (char *)fmrb_sys_malloc(size);
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (p && ctx) s_script[ctx->app_id] = p;
    return p;
}

static void script_free(char *p) {
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (ctx) s_script[ctx->app_id] = NULL;
    fmrb_sys_free(p);
}

void fmrb_app_script_free(fmrb_app_task_context_t *ctx) {
    char *p = s_script[ctx->app_id];
    s_script[ctx->app_id] = NULL;
    if (p) fmrb_sys_free(p);
}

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
    buffer = script_alloc(file_size + 1 + sizeof(AUTOSTART_CALL));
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
        script_free(buffer);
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

/*
 * A Web app (doc/rack_server) is launched by its .app.toml, which carries
 * `rack = "config.ru"` and has no script (the spawner checked the key). Its
 * program is the server app of picoruby-fmrb-rack: naming it sets the gem up
 * in this VM (a lazy gem), and AUTOSTART_CALL starts it, as the only app
 * class there is. It reads the toml (FmrbApp.script_path) itself.
 */
#define RACK_BOOT_SOURCE "FmrbRack.server_app\n"

static bool is_rack_app_path(const char* filepath)
{
    size_t n = strlen(filepath);
    return n > 5 && strcmp(filepath + n - 5, ".toml") == 0;
}

static char* rack_boot_script(size_t* out_size)
{
    size_t n = sizeof(RACK_BOOT_SOURCE) - 1;
    char* buffer = script_alloc(n + 1 + sizeof(AUTOSTART_CALL));
    if (!buffer) {
        return NULL;
    }
    memcpy(buffer, RACK_BOOT_SOURCE, n + 1);
    *out_size = n;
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
void log_pool_usage(const fmrb_app_task_context_t *ctx, const char *when, bool as_error)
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
#ifdef FMRB_PICO_AOT
    // Before the baseline: it puts a C function in the place of another one,
    // which a dump refuses when the baseline has no name for it.
    if (ctx->movable || ctx->load_mode == FMRB_LOAD_MODE_CHECKPOINT) fmrb_app_native_watch_requires(ctx);
#endif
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
#ifdef FMRB_NO_OTHER_LANGS
    // Not in this build (a Mini board, FMRB_OTHER_LANGS=0): the spawner
    // refuses a .lua before it gets here.
    FMRB_LOGE(TAG, "[%s] Lua is not in this build", ctx->app_name);
    return -1;
#else
    ctx->lua = fmrb_lua_newstate(ctx);
    if (!ctx->lua) {
        FMRB_LOGE(TAG, "[%s] Failed to open Lua VM", ctx->app_name);
        return -1;
    }
    fmrb_lua_openlibs(ctx->lua);

    FMRB_LOGI(TAG, "[%s] Lua VM created with mempool=%d",
              ctx->app_name, ctx->mempool_id);
    return 0;
#endif
}

// Last error buffer (PSRAM on ESP32)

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
#ifdef FMRB_NO_OTHER_LANGS
    FMRB_LOGE(TAG, "[%s] MicroPython is not in this build", ctx->app_name);
    return -1;
#else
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
#endif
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
 * The compiler's first error as the app's last error: "file.rb:12: message".
 * The start call after the file (AUTOSTART_CALL) is not the user's: an error
 * found there, a missing end, is on the last line of the file.
 */
static void set_compile_error(fmrb_app_task_context_t *ctx, const mrc_ccontext *cc,
                              const char *text, size_t len)
{
    const mrc_diagnostic_list *d = cc->diagnostic_list;
    while (d && d->code != MRC_PARSER_ERROR && d->code != MRC_GENERATOR_ERROR) {
        d = d->next;
    }
    if (!d || !d->message) {
        set_last_error(ctx, "Compile error (unknown)", NULL);
        return;
    }
    uint32_t last = 1;
    for (size_t i = 0; i + 1 < len; i++) {
        if (text[i] == '\n') last++;
    }
    const char *file = d->filename ? d->filename : ctx->filepath;
    const char *slash = strrchr(file, '/');
    char msg[256];  // a longer message is cut
    unsigned line = (unsigned)(d->line > last ? last : d->line);
    fmrb_snprintf(msg, sizeof(msg), "%s:%u: %s", slash ? slash + 1 : file, line, d->message);
    set_last_error(ctx, msg, NULL);
    set_last_error_place(file, strlen(file), (int)line);
}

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

        script_buffer = is_rack_app_path(filepath) ? rack_boot_script(&script_size)
                                                   : load_script_file(filepath, &script_size);
        if (!script_buffer) {
            FMRB_LOGE(TAG, "[%s] Failed to load script file: %s", ctx->app_name, filepath);
            return -1;
        }
        need_free_script = true;

#ifdef FMRB_PICO_AOT
        // Before mruby's compiler takes anything, so that only one of the two
        // holds a parsed file at a time
        fmrb_app_native_make(ctx, script_buffer, script_size);
#endif
        mrc_ccontext *cc = mrc_ccontext_new(ctx->mrb);
        if (!cc) {
            FMRB_LOGE(TAG, "[%s] Failed to create compile context", ctx->app_name);
            script_free(script_buffer);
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
                set_compile_error(ctx, cc, script_buffer, script_size - (sizeof(AUTOSTART_CALL) - 1));
                FMRB_LOGE(TAG, "[%s] %s", ctx->app_name, s_last_error_msg);
                notify_error_to_kernel(ctx);
            }
            // After a longjmp out of a half-finished compile, cc's innards are
            // in an unknown state; freeing it could be a second crash. Its
            // memory came from this app's pool, which is torn down with the
            // failed spawn anyway, so it is left to that.
            if (ctx->mrb->exc != (struct RObject *)ctx->mrb->nomem_err) {
                mrc_ccontext_free(cc);
            }
            script_free(script_buffer);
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
            script_free(script_buffer);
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
#ifndef FMRB_NO_OTHER_LANGS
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
#endif

/**
 * Execute Lua script
 * @return 0 on success, -1 on error
 */
static int execute_lua_script(fmrb_app_task_context_t* ctx,
                              fmrb_load_mode_t load_mode,
                              void* load_data) {
#ifdef FMRB_NO_OTHER_LANGS
    (void)ctx; (void)load_mode; (void)load_data;
    return -1;
#else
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
            script_free(script_buffer);
            return -1;
        }

        FMRB_LOGI(TAG, "[%s] Lua script compiled successfully", ctx->app_name);

        // Free script buffer immediately after compilation (no longer needed)
        script_free(script_buffer);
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
#endif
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
#ifdef FMRB_NO_OTHER_LANGS
    (void)ctx; (void)load_mode; (void)load_data;
    return -1;
#else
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
    script_free(script_buffer);

    if (ret != FMRB_OK) {
        // fmrb_mp_exec has already logged the traceback.
        return -1;
    }

    FMRB_LOGI(TAG, "[%s] Python script executed successfully", ctx->app_name);
    return 0;
#endif
}

/**
 * Execute BASIC script
 * @return 0 on success, -1 on error
 */
static int execute_basic_script(fmrb_app_task_context_t* ctx,
                                fmrb_load_mode_t load_mode,
                                void* load_data) {
#ifdef FMRB_NO_OTHER_LANGS
    (void)ctx; (void)load_mode; (void)load_data;
    return -1;
#else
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
            script_free(script_buffer);
            return -1;
        }

        FMRB_LOGI(TAG, "[%s] BASIC program loaded successfully", ctx->app_name);

        // Free script buffer immediately after loading (no longer needed)
        script_free(script_buffer);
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
#endif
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
void destroy_vm(fmrb_app_task_context_t* ctx, bool forced) {
#ifdef FMRB_PICO_AOT
    fmrb_app_native_release(ctx);
#endif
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
#ifndef FMRB_NO_OTHER_LANGS
                    fmrb_lua_close(ctx->lua);
#endif
                }
                ctx->lua = NULL;
            }
            break;
        case FMRB_VM_TYPE_BASIC:
            if (ctx->basic) {
                FMRB_LOGI(TAG, "[%s] Closing BASIC VM", ctx->app_name);
#ifndef FMRB_NO_OTHER_LANGS
                fmrb_basic_close(ctx->basic);
#endif
                ctx->basic = NULL;
            }
            break;
        case FMRB_VM_TYPE_MICROPYTHON:
            if (ctx->mp_active) {
                FMRB_LOGI(TAG, "[%s] Closing MicroPython VM", ctx->app_name);
#ifndef FMRB_NO_OTHER_LANGS
                fmrb_mp_close(ctx);
#endif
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
    // The code of C libraries (NativeLib) the app had open. After the VM: what
    // mrb_close frees has given its use back already, and this is the rest
    // (all of them after a forced kill, whose task is deleted by now).
    fmrb_nlib_app_ended(ctx->app_id);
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
void release_spinel_gems(fmrb_app_task_context_t* ctx, fmrb_task_handle_t task) {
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
void app_task_main(void* arg) {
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
#ifdef FMRB_NO_OTHER_LANGS
            ctx->basic = NULL;  // not in this build (the spawner refuses a .bas)
#else
            ctx->basic = fmrb_basic_newstate(ctx);
#endif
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
    // The camera, when the VM's end above has not closed it. Its close waits
    // for a bus under g_ctx_lock: not before that lock, because a kill whose
    // grace ends just then would delete this task on its way into the cleanup.
    // Whoever has the bus takes no g_ctx_lock.
    fmrb_camera_release_owner(fmrb_task_get_current());
#ifndef CONFIG_IDF_TARGET_LINUX
    // Release HW resources (I2C, RMT, GPIO pins)
    hw_proxy_release_resources((hw_proxy_task_handle_t)fmrb_task_get_current());
#endif

    // Free script buffer AFTER VM is closed (IRep may reference this buffer)
    if (need_free_script && script_buffer) {
        script_free(script_buffer);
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
    fmrb_app_sync_cursor();  // no longer RUNNING: a pointer it hid comes back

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

void app_task_test(void* arg) {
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
