#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "fmrb_err.h"
#include "fmrb_mem_config.h"
#include "fmrb_task_config.h"
#include "fmrb_rtos.h"
#include "fmrb_gfx_drawer.h"

// Forward declarations to avoid circular dependencies with other components
typedef struct lua_State lua_State;
typedef struct mrb_state mrb_state;
typedef struct basic_state basic_state_t;

#define FMRB_MAX_APP_NAME (32)
#define FMRB_MAX_PATH_LEN (128)

// Load mode for script loading
typedef enum {
    FMRB_LOAD_MODE_BYTECODE = 0,  // Load from precompiled bytecode
    FMRB_LOAD_MODE_FILE = 1,       // Load from source file
    FMRB_LOAD_MODE_CHECKPOINT = 2, // Restore an mruby checkpoint image (.ckpt, doc/checkpoint;
                                   // only the builds with FMRB_HAVE_CHECKPOINT spawn it)
} fmrb_load_mode_t;

// State machine for app lifecycle (strict transitions enforced)
typedef enum {
    PROC_STATE_FREE = 0,        // Slot available
    PROC_STATE_INIT,            // Context allocated, VM initialized, ready to start
    PROC_STATE_RUNNING,         // VM running
    PROC_STATE_SUSPENDED,       // Temporarily suspended
    PROC_STATE_STOPPING,        // Shutdown requested
} fmrb_proc_state_t;

enum FMRB_APP_TYPE{
    APP_TYPE_KERNEL = 0,
    APP_TYPE_SYSTEM_APP,
    APP_TYPE_USER_APP,
    APP_TYPE_MAX
};

// VM Type for multi-VM support.
// Append only: the numbers are mirrored by the kernel's app-info snapshot
// (fmrb_spx_kernel.c / picoruby-fmrb-kernel kernel.c) and by the taskbar's
// colour table, so renumbering silently mislabels running apps.
typedef enum {
    FMRB_VM_TYPE_MRUBY = 0,      // PicoRuby/mruby
    FMRB_VM_TYPE_LUA,            // Lua
    FMRB_VM_TYPE_BASIC,          // BASIC
    FMRB_VM_TYPE_NATIVE,         // Native C function
    FMRB_VM_TYPE_MICROPYTHON,    // MicroPython
    FMRB_VM_TYPE_WASM,           // wasm (WAMR, .app.wasm; P4, S3 and Linux: FMRB_HAVE_WASM)
    FMRB_VM_TYPE_MAX
} fmrb_vm_type_t;

// FreeRTOS TLS slot index for app context
#define FMRB_APP_TLS_INDEX 1

// Extra canvases of one app (FmrbApp#create_canvas_gfx), doc/game_tiles_sprites
// C1: Modern 4, Retro (and the mini boards) 2.
//
// FMRB_APP_EXTRA_CANVAS_SLOTS sizes the slots in the context below, so it must
// be the same in every component of a build: it follows the chip, from
// sdkconfig.h, and never FMRB_HW_FAMILY_MODERN, which only the components
// that call fmrb_add_hw_defines() see. The ESP32-S3 (Retro and the mini
// boards) keeps the 2 slots it had, so its context pool does not grow; the
// P4, the simulator of either family and the hosted builds have 4.
//
// FMRB_APP_MAX_EXTRA_CANVAS is how many an app may make on this family; only
// code that gets the family macros may use it (fmrb_app_canvas.c, the app
// ports). Loops over the slots use FMRB_APP_EXTRA_CANVAS_SLOTS.
#if defined(__has_include)
#if __has_include("sdkconfig.h")
#include "sdkconfig.h"
#endif
#endif
#if defined(CONFIG_IDF_TARGET_ESP32S3)
#define FMRB_APP_EXTRA_CANVAS_SLOTS 2
#else
#define FMRB_APP_EXTRA_CANVAS_SLOTS 4
#endif
#if defined(FMRB_HW_FAMILY_MODERN)
#define FMRB_APP_MAX_EXTRA_CANVAS 4
#define FMRB_APP_EXTRA_CANVAS_FAMILY "Modern"
#elif defined(FMRB_HW_FAMILY_MINI)
#define FMRB_APP_MAX_EXTRA_CANVAS 2
#define FMRB_APP_EXTRA_CANVAS_FAMILY "Mini"
#else
#define FMRB_APP_MAX_EXTRA_CANVAS 2
#define FMRB_APP_EXTRA_CANVAS_FAMILY "Retro"
#endif
#ifdef __cplusplus
static_assert(FMRB_APP_MAX_EXTRA_CANVAS <= FMRB_APP_EXTRA_CANVAS_SLOTS,
              "the family's extra canvases must fit the context's slots");
static_assert(FMRB_APP_EXTRA_CANVAS_SLOTS <= 8,
              "extra_canvas_hidden keeps one bit per slot");
#else
_Static_assert(FMRB_APP_MAX_EXTRA_CANVAS <= FMRB_APP_EXTRA_CANVAS_SLOTS,
               "the family's extra canvases must fit the context's slots");
_Static_assert(FMRB_APP_EXTRA_CANVAS_SLOTS <= 8,
               "extra_canvas_hidden keeps one bit per slot");
#endif

// Type-safe app task context
typedef struct fmrb_app_task_context_s {
    fmrb_proc_id_t        app_id;
    fmrb_proc_state_t     state;
    enum FMRB_APP_TYPE    type;
    char                  app_name[FMRB_MAX_APP_NAME];      // UTF-8, null-terminated
    char                  filepath[FMRB_MAX_PATH_LEN];      // Script file path (for FILE load mode)

    // Multi-VM support
    fmrb_vm_type_t        vm_type;           // VM type (mruby, lua, basic, native)
    union {
        mrb_state*        mrb;               // mruby VM pointer
        lua_State*        lua;               // Lua VM pointer
        basic_state_t*    basic;             // BASIC VM pointer
        // MicroPython has no per-app VM handle: its state is global and only
        // one app may hold it (see fmrb_mp.h). This flag stands in for the
        // pointer so the create/destroy paths keep the same shape.
        bool              mp_active;
        void*             vm_generic;        // Generic VM pointer
    };

    void*                 est;               // Estalloc Pointer
    // The request the mruby or Lua VM's allocator last failed and left to
    // the collector (fmrb_est_grow_mruby, fmrb_lua.c): the VM collects and
    // asks again with the same pointer and size, and a second failure of it
    // adds a page. Written only by the app's own task.
    const void*           grow_wait_ptr;
    size_t                grow_wait_size;
    // Spinel only: the program this app runs (its init function), while its
    // instance is up. A generated Spinel program keeps part of its state in
    // file-scope statics -- the exception stack among them -- so two instances
    // of the same program would share them; fmrb_app_spinel_claim refuses the
    // second one. NULL when the app runs no Spinel program.
    const void*           spinel_program;
    // .app.toml single_instance / exclusive_group: who this app may not run
    // beside (fmrb_app_launch_claim). launch_claimed is set once the app has
    // passed that check and counts against later launches; it is cleared when
    // the app ends, so a slot on its way out does not refuse the next launch.
#define FMRB_EXCLUSIVE_GROUP_MAX 16
    char                  exclusive_group[FMRB_EXCLUSIVE_GROUP_MAX]; // "" = none
    bool                  single_instance;
    bool                  launch_claimed;
    // .app.toml movable: the app declared it may be written to a checkpoint
    // image and go on elsewhere (doc/checkpoint, D6). Only the builds that
    // carry mruby-checkpoint act on it (FMRB_HAVE_CHECKPOINT).
    bool                  movable;
    // The app asked for a large pool (large_memory = 1). On the S3 an ordinary
    // app may run in a large pool too, so mempool_id alone does not say it.
    bool                  large_memory;
    // wasm apps only: the .app.toml wasm_memory_pages as written (doc/wasm_apps
    // decision 27). 0: not set (the default, FMRB_WASM_DEFAULT_MEMORY_PAGES);
    // -1: set to something that is not a whole number of 1 or more. The wasm
    // runtime checks it against the app's frame and refuses a bad value.
    int32_t               wasm_memory_pages;
    enum FMRB_MEM_POOL_ID mempool_id;        // Memory Pool ID
    fmrb_mem_handle_t     mem_handle;        // Memory alloc handle
    fmrb_semaphore_t      semaphore;         // Type-safe semaphore
    fmrb_task_handle_t    task;              // FreeRTOS task handle
    uint32_t              gen;               // Generation counter for reuse detection
    bool                  headless;          // Headless app flag (no graphics, no canvas)
    uint16_t              window_width;      // Window Width(if headless, =0)
    uint16_t              window_height;     // Window Height(if headless, =0)
    uint16_t              window_pos_x;
    uint16_t              window_pos_y;
    uint8_t               z_order;           // Z-order (0=back, higher=front)
    uint16_t              canvas_id;         // Canvas ID (0 for headless apps)
    bool                  has_background_canvas; // Desktop only: has additional bg canvas (z=0)
    uint16_t              bg_canvas_id;      // Background canvas ID (0 if none)
    // Extra canvases created by the app at runtime (FmrbApp#create_canvas_gfx,
    // e.g. a hardware-scrolled map layer). Registered here so the kernel's
    // suspend/resume visibility control and the C-level cleanup on kill/crash
    // cover them like the main canvas (0 = empty slot). The slots are
    // FMRB_APP_EXTRA_CANVAS_SLOTS (above the struct), how many an app may
    // take is FMRB_APP_MAX_EXTRA_CANVAS.
    uint16_t              extra_canvas_ids[FMRB_APP_EXTRA_CANVAS_SLOTS];
    bool                  fullscreen;        // Fullscreen app flag
    // App consents to being parked by Ctrl+Tab: suspended with canvases
    // hidden (fmrb_app_suspend does both; pixels and state are preserved),
    // and brought back to fullscreen later. Opt-in because a parked app is
    // frozen mid-flight -- e.g. one holding APU voices would keep sounding.
    // Without this, Ctrl+Tab in fullscreen is ignored.
    bool                  fullscreen_switchable;
    // How the app's fullscreen may be sized, FMRB_FULLSCREEN_* bits
    // (.app.toml fullscreen_hires / fullscreen_any_size, doc/fullscreen_hires/,
    // doc/modern_resolution/). Only declarations: the kernel decides the
    // screen, from fmrb_app_screen_mode_size.
    uint8_t               fullscreen_flags;
    bool                  resizable;         // Allow window resize (default: false)
    uint16_t              min_window_width;  // Per-app minimum width (0 = use global default)
    uint16_t              min_window_height; // Per-app minimum height (0 = use global default)
    bool                  rounded_corners;   // Window has rounded corners; if false, canvas is opaque (skips transparent compositing)
    // No frame, title bar or close button (.app.toml window_frame = "none",
    // doc/frameless_window/): the base draws none of them, the whole canvas
    // is a colour-keyed region, and the kernel does not treat the top rows
    // as a title bar. The canvas is colour-keyed even without rounded corners.
    bool                  frameless;
    // How the kernel drags this window (.app.toml window_drag): one of
    // FMRB_WINDOW_DRAG_*. Resolved at spawn: a framed window defaults to
    // TITLE, a frameless one to ANYWHERE.
    uint8_t               window_drag;
    // The extra canvases the app hid (FmrbGfx#set_visible(false)), one bit
    // per slot of extra_canvas_ids. The kernel's resume shows only the others,
    // so a canvas the app hid stays hidden across a suspend. It sits in what
    // was padding before load_mode, so the context does not grow.
    uint8_t               extra_canvas_hidden;
    // The app hid the mouse pointer (FmrbApp.set_cursor_visible(false)). It
    // counts only while the app is RUNNING: fmrb_app_sync_cursor.
    bool                  cursor_hidden;

    // Load mode and data (replaces encoded user_data pointer tagging)
    fmrb_load_mode_t      load_mode;         // How to load the script
    void*                 load_data;         // Bytecode ptr or filepath ptr

    // Cooperative termination flag. Set by runtimes that poll APP_CONTROL
    // messages (Lua hook, BASIC run loop) when the kernel requests close
    // via {"cmd": "stop"}. The VM unwinds and the task exits normally so
    // canvas/queue cleanup in the task wrapper runs.
    volatile bool         should_exit;

    // Non-zero while the task is blocked in a synchronous round trip whose
    // reply context lives on its own stack (graphics sync commands, file
    // transfer). Deleting the task there would leave the host task or the
    // transport about to write into a stack that is being reused, so the
    // forced kill waits for this to clear instead. Incremented and
    // decremented by the waiting task itself, so no lock is needed; it is a
    // counter rather than a flag only to stay correct if a wait ever nests.
    volatile uint8_t      sync_io_depth;

    // Set by the app's own task as the very last thing before it parks at the
    // end of its cleanup (app_task_main), after its last log line and its exit
    // message. STOPPING alone is not enough to delete the task: the state is
    // published while the task still has those to do, and a task deleted in
    // the middle of one keeps the lock it holds (stdout, the message
    // registry) for good, which stops every other task that logs.
    volatile bool         parked;

    // Set when this app was ASKED to end: the kernel's kill, an app calling
    // FmrbApp#stop (the close button, Ctrl+Q, a script that finished), or a
    // Lua/BASIC runtime latching a "stop" control message. It is the only way
    // to tell an intended exit from a crash: a script can catch its app's
    // exception itself (a rescue around its own start), and then its task
    // ends as normally as any other and C cannot see the difference.
    //
    // Read by the kernel when the app exits, to decide whether something that
    // asked to be restarted should be started again. Without it, "kill" would
    // be undone a second later, which is worse than not restarting at all.
    volatile bool         expected_stop;

    // Set once the app has its main canvas, which is the first moment it can
    // be said to have started: every runtime gets there only after loading
    // and compiling its script. fmrb_app_notify_started reports that to the
    // kernel, and this keeps it to one report per app.
    bool                  started_notified;

    // Set when the app's FmrbApp instance is made (FmrbApp#_init, headless
    // apps included). An mruby app file need not end with the code that makes
    // and starts its app: the loader puts a start (FmrbApp._app_to_start) after
    // the file's code, which starts the FmrbApp subclass the file defined
    // unless this is already set -- so a file that still starts its app
    // itself is not started twice. A checkpoint restore runs no such call
    // (the image carries its instance).
    bool                  app_instance_made;

    // The app shell running this app (fmrb_app_shell.h), or NULL. Its state
    // is on the app task's own stack while fmrb_app_shell_run runs; this is
    // how the engine's binding reaches it on the app's behalf.
    void*                 shell;

    // mruby only: the program's own Task object (the one the app file runs
    // in), or NULL. An exception that ends it is reported when mrb_task_run
    // returns (report_mruby_result); a Task the program made itself is
    // reported by the mruby-task hook (mrb_task_ended_by_exception in
    // fmrb_app.c), which tells the two apart by this. Compared only, never
    // dereferenced.
    const void*           mruby_program_task;

    // A full collection asked for from outside the app (the debug server's
    // "gc", doc/regression/usage.md): the asker bumps gc_req, the app's own
    // task collects at its next message wait -- a safe point of its engine --
    // and copies gc_req to gc_done. Only the asker writes gc_req and only the
    // app's task writes gc_done. Nothing raises gc_req unless asked, so the
    // wait pays one compare.
    volatile uint32_t     gc_req;
    volatile uint32_t     gc_done;

    // The app's FmrbGfx below the app boundary: canvas, drawing origin and
    // area of each (fmrb_gfx_drawer.h, doc/app_boundary W4b). The receiver
    // number of a boundary FmrbGfx function is an index here.
    fmrb_gfx_drawer_t     gfx_drawers[FMRB_GFX_DRAWERS_MAX];
} fmrb_app_task_context_t;

/**
 * @brief Whether a full collection was asked of this app (see gc_req)
 *
 * Called by a runtime at a point where its own collector may run. When it
 * returns true the runtime collects and then calls fmrb_app_gc_finish() with
 * the sequence number written to *seq.
 */
static inline bool fmrb_app_gc_take(const fmrb_app_task_context_t* ctx, uint32_t* seq) {
    if (!ctx || ctx->gc_req == ctx->gc_done) return false;
    *seq = ctx->gc_req;
    return true;
}

/**
 * @brief Report a collection asked with gc_req as done
 */
static inline void fmrb_app_gc_finish(fmrb_app_task_context_t* ctx, uint32_t seq) {
    __atomic_store_n(&ctx->gc_done, seq, __ATOMIC_RELEASE);
}

/**
 * @brief Tell the kernel the app is up (main canvas created)
 *
 * The counterpart of the error notification: the kernel shows a "starting"
 * indicator from the spawn request until one of the two arrives. Safe to call
 * more than once; only the first call reports.
 */
void fmrb_app_notify_started(fmrb_app_task_context_t* ctx);

// fullscreen_flags bits (fmrb_app_task_context_t).
//
// HIRES (.app.toml fullscreen_hires): laid out for 640x360. On Modern's
// standard 426x240 screen the display switches to 640x360 while the app is
// the fullscreen top (doc/fullscreen_hires/); on the 640x360 screen it takes
// that as it is.
//
// ANY_SIZE (.app.toml fullscreen_any_size): lays itself out at whatever size
// it is given. On Modern's 640x360 screen it takes the whole screen, where an
// app with neither bit is shown on a 426x240 screen while it is the fullscreen
// top (doc/modern_resolution/, R1b).
//
// Both (the editor): the 640x360 screen where there is one, else the whole
// screen. On the native compositor's screen wider than Modern's
// (doc/linux_native L9e), which has no mode to switch to, a HIRES app gets
// 640x360 shown alone at the output's largest whole scale, a HIRES|ANY_SIZE
// one the whole screen, and the others Modern's 426x240.
#define FMRB_FULLSCREEN_HIRES     0x01
#define FMRB_FULLSCREEN_ANY_SIZE  0x02

// window_drag values (fmrb_app_task_context_t): where the kernel lets the
// user drag the window. TITLE is the title bar (the top rows); ANYWHERE holds
// a left press anywhere in the window and turns it into a drag once the
// pointer has moved a few pixels (a press released before that reaches the
// app as a click); NONE never drags (the app may move itself).
#define FMRB_WINDOW_DRAG_TITLE    0
#define FMRB_WINDOW_DRAG_ANYWHERE 1
#define FMRB_WINDOW_DRAG_NONE     2

// Spawn attributes for creating new app task
typedef struct {
    fmrb_proc_id_t        app_id;           // Fixed slot ID
    enum FMRB_APP_TYPE    type;
    const char*           name;

    // Multi-VM support
    fmrb_vm_type_t        vm_type;          // VM type (mruby, lua, native)
    fmrb_load_mode_t      load_mode;        // Load mode (bytecode, file)
    union {
        const unsigned char*  bytecode;     // Bytecode (mruby irep, Lua chunk, etc.)
        const char*           filepath;     // Script file path
        void (*native_func)(void*);         // Native C function pointer
    };
    // A built-in (BYTECODE) app's path in place of a file's: what ps shows
    // and single_instance compares ("default/transfer"). NULL: none, as for
    // the other built-ins.
    const char*           builtin_path;

    uint32_t              stack_words;      // Stack size in words (not bytes)
    fmrb_task_priority_t  priority;
    uint32_t              flags;            // FMRB_TASK_FLAG_* bitfield
    fmrb_base_type_t      core_affinity;    // -1 = no affinity, 0/1 = specific core (legacy)
    bool                  headless;         // Headless app flag (no graphics, no canvas)
    bool                  has_background_canvas; // Desktop only: create bg canvas (z=0)
    bool                  fullscreen;       // Fullscreen app (suspend others, no menu bar)
    bool                  fullscreen_switchable; // App survives fullscreen park/unpark (see context struct)
    uint8_t               fullscreen_flags; // FMRB_FULLSCREEN_* (see context struct)
    bool                  resizable;        // Allow window resize (default: false)
    bool                  large_memory;     // Use a large pool (2x the ordinary one; one of them, two on the S3)
    uint8_t               max_pages;        // .app.toml max_pages, already clamped (0 = the default limit)
    bool                  unlimited_memory; // .app.toml unlimited_memory: no page limit (hosted builds only)
    int32_t               wasm_memory_pages; // .app.toml wasm_memory_pages (see the context struct)
    bool                  single_instance;  // Refuse a second copy of this app (same file)
    bool                  movable;          // May be written to a checkpoint image (.app.toml movable)
    const char*           exclusive_group;  // Refuse while another app of this group runs (NULL = none)
    uint16_t              window_width;     // Window Width (if headless, =0)
    uint16_t              window_height;    // Window Height (if headless, =0)
    uint16_t              window_pos_x;
    uint16_t              window_pos_y;
    uint16_t              min_window_width;  // Per-app minimum width (0 = use global default)
    uint16_t              min_window_height; // Per-app minimum height (0 = use global default)
    bool                  rounded_corners;   // Window has rounded corners (default: true). false = opaque canvas, no transparent compositing
    bool                  frameless;         // No frame (see the context struct)
    uint8_t               window_drag;       // FMRB_WINDOW_DRAG_* (see the context struct)
} fmrb_spawn_attr_t;

// App info for ps-style listing
typedef struct {
    fmrb_proc_id_t        app_id;
    fmrb_proc_state_t     state;
    enum FMRB_APP_TYPE    type;
    char                  app_name[FMRB_MAX_APP_NAME];
    uint32_t              gen;
    fmrb_task_handle_t    task;
    fmrb_task_priority_t  stack_high_water; // Remaining stack (words)
    // No window and no canvas (default_window_mode = "background"). Listings
    // that are about windows -- the taskbar -- leave these out; listings that
    // are about processes (ps, the monitor) keep them.
    bool                  headless;

    // Memory statistics
    fmrb_vm_type_t        vm_type;          // VM type (mruby, lua, native)
    size_t                mem_total;        // Total memory pool size
    size_t                mem_used;         // Used memory
    size_t                mem_free;         // Free memory
    int32_t               mem_frag;         // Fragmentation count or block count

    // Spinel (NATIVE) only: begin/catch stack depth high-waters, the
    // observations SP_EXC_STACK_MAX / SP_CATCH_STACK_MAX are sized from.
    // 0 for other VM types.
    int32_t               exc_hw;
    int32_t               catch_hw;
} fmrb_app_info_t;

// Window info for hit testing
typedef struct {
    uint8_t               pid;              // Process ID
    // Placed in what was padding (after pid, after resizable): the struct
    // stays 50 bytes, and a static copy of the list stays the same size.
    uint8_t               drag;             // FMRB_WINDOW_DRAG_*
    char                  app_name[FMRB_MAX_APP_NAME];  // Application name
    uint16_t              x;                // Window X position
    uint16_t              y;                // Window Y position
    uint16_t              width;            // Window width
    uint16_t              height;           // Window height
    uint8_t               z_order;          // Z-order (0=back, higher=front)
    bool                  fullscreen;       // Fullscreen app flag
    bool                  resizable;        // Allow window resize
    bool                  frameless;        // No frame: the top rows are not a title bar
    uint16_t              min_width;        // Per-app minimum width (0 = use global default)
    uint16_t              min_height;       // Per-app minimum height (0 = use global default)
} fmrb_window_info_t;

// Core APIs
bool fmrb_app_init(void);
// Make *slot (a mutex) the first time it is asked for, under the app table's
// lock, so two tasks asking at once get the same one: a part that needs a
// lock only once an app uses it (the app UART) pays for it then. Never call
// it while holding the app table's lock. NULL when it could not be made.
fmrb_semaphore_t fmrb_app_mutex_once(fmrb_semaphore_t* slot);
fmrb_err_t fmrb_app_spawn(const fmrb_spawn_attr_t* attr, int32_t* out_id);
fmrb_err_t fmrb_app_spawn_simple(const fmrb_spawn_attr_t* attr, int32_t* out_id);
bool fmrb_app_kill(int32_t id);
bool fmrb_app_stop(int32_t id);
bool fmrb_app_reap(int32_t id);  // External delete after self-cleanup (called from kernel)

/**
 * @brief Note that this app is ending because it was asked to.
 *
 * Sets the context's expected_stop (see the struct). Called from the kernel
 * before it asks an app to end, and by an app about to end itself
 * (FmrbApp#stop). Idempotent, and a no-op for a pid with no context.
 *
 * @return false when the pid has no live context.
 */
bool fmrb_app_mark_expected_stop(int32_t id);

/**
 * @brief Whether this app's exit was asked for (expected_stop).
 *
 * Meaningful only while the context is still there, which for the kernel means
 * before it reaps the slot.
 */
bool fmrb_app_was_expected_stop(int32_t id);
bool fmrb_app_suspend(int32_t id);
bool fmrb_app_resume(int32_t id);

/**
 * @brief Show or hide the mouse pointer for the calling app
 *
 * The pointer is hidden while an app that hid it is RUNNING. It comes back
 * by itself when the app ends (however it ends) or is suspended, and is
 * hidden again when the app is resumed.
 */
void fmrb_app_set_cursor_visible(bool visible);

/**
 * @brief Work out again whether the mouse pointer is hidden
 *
 * Called where an app stops or starts being RUNNING. Not under the context
 * lock: it takes it, and sends to the drawing side.
 */
void fmrb_app_sync_cursor(void);
int32_t fmrb_app_ps(fmrb_app_info_t* list, int32_t max_count);

// What fmrb_app_ps leaves out, for one app: read only when asked (the remote
// control's /app/list, the debug server's ps) from what the pool already
// keeps, so nothing is kept or updated for it.
typedef struct {
    size_t   mem_peak;       // The pool's high-water mark (mruby, Spinel; 0 otherwise)
    size_t   mem_largest;    // The largest free block of the pool (mruby, Spinel; 0 otherwise)
    uint8_t  extra_canvases; // Canvases made with FmrbApp#create_canvas_gfx
} fmrb_app_usage_t;

/**
 * @brief The figures of fmrb_app_usage_t for app id, if its slot holds the
 *        generation gen (the one fmrb_app_ps gave).
 * @return false when the slot is free or was taken by another app since.
 */
bool fmrb_app_usage(int32_t id, uint32_t gen, fmrb_app_usage_t *out);

/** @brief The engine of a VM type as a short name ("mruby", "spinel", "lua", ...). */
const char *fmrb_vm_type_name(fmrb_vm_type_t t);

// fmrb_app_gc_request / fmrb_app_gc_poll results
#define FMRB_APP_GC_DONE      0   // collected
#define FMRB_APP_GC_PENDING   1   // asked, not collected yet
#define FMRB_APP_GC_SKIPPED   2   // not RUNNING, or an engine that does not answer
#define FMRB_APP_GC_GONE      3   // the app ended (or its slot was reused)

/**
 * @brief Ask an app for a full collection in its own task (debug server)
 *
 * Only mruby and Spinel (NATIVE) apps answer, at their next message wait.
 * Nothing waits here: poll with fmrb_app_gc_poll() using *gen and *seq.
 *
 * @return FMRB_APP_GC_PENDING when asked, FMRB_APP_GC_SKIPPED otherwise
 */
int fmrb_app_gc_request(int32_t id, uint32_t* gen, uint32_t* seq);

/**
 * @brief Whether the collection fmrb_app_gc_request asked for has run
 *
 * @return FMRB_APP_GC_DONE, FMRB_APP_GC_PENDING or FMRB_APP_GC_GONE
 */
int fmrb_app_gc_poll(int32_t id, uint32_t gen, uint32_t seq);

/**
 * @brief Collect in every running app, or in pid alone, and wait for them
 *
 * Asks each app with fmrb_app_gc_request() and polls until all have collected
 * or max_ms (<= 0: 3000) has passed. An app `skip` names (may be NULL) is not
 * asked. For the test paths (the debug server's "gc", devctl's /sys/gc): a
 * Spinel app's collection here also sweeps its strings (fmrb_spinel_gc_full).
 *
 * @param pid    an app id, or -1 for every app
 * @param list   FMRB_MAX_APPS entries: the apps asked
 * @param status FMRB_MAX_APPS entries: FMRB_APP_GC_* for each (PENDING: timed out)
 * @return the number of apps filled in (0 when pid is not running)
 */
int32_t fmrb_app_gc_all(int32_t pid, int max_ms, bool (*skip)(int pid),
                        fmrb_app_info_t* list, int* status);

/** @brief "done", "timeout" (PENDING), "gone" or "skipped" */
const char* fmrb_app_gc_status_name(int status);

/**
 * @brief Process-set generation counter, bumped on every state transition.
 *
 * Cheap change detector for UI polls: call fmrb_app_ps() (which allocates)
 * only when this value moved since the last poll.
 */
uint32_t fmrb_app_proc_generation(void);

// Context access
static inline fmrb_app_task_context_t* fmrb_current(void) {
    return (fmrb_app_task_context_t*)fmrb_task_get_tls(fmrb_task_get_current(), FMRB_APP_TLS_INDEX);
}

fmrb_app_task_context_t* fmrb_app_get_context_by_id(int32_t id);

/**
 * @brief Whether a user app is there, in whatever state.
 *
 * Reads the table without its lock, for a watch that must not wait for a lock
 * a stuck task holds: what it says may be a moment old.
 */
bool fmrb_app_any_user_app(void);

fmrb_err_t fmrb_app_spawn_app(const char* app_name, int32_t* out_pid);

#ifdef FMRB_HAVE_CHECKPOINT
/*
 * Moving an mruby app with mruby-checkpoint (doc/checkpoint). Only the builds
 * whose libmruby carries the gem (the Linux simulation and the native
 * program) have these; main/app/fmrb_app_checkpoint.c is empty elsewhere.
 */

/** Result of the last checkpoint asked of an app (fmrb_app_checkpoint_poll). */
typedef enum {
    FMRB_APP_CKPT_NONE = 0,     // nothing asked
    FMRB_APP_CKPT_PENDING,      // asked, the app has not answered yet
    FMRB_APP_CKPT_WRITTEN,      // the image is written; the app closes
    FMRB_APP_CKPT_REFUSED,      // the app could not be written (reason given)
    FMRB_APP_CKPT_HELD,         // written and held: waits to be closed or let go on
    FMRB_APP_CKPT_CLOSED,       // was held, and closes (the image went on elsewhere)
    FMRB_APP_CKPT_CONTINUED,    // was held, and goes on (reason given)
} fmrb_app_ckpt_status_t;

/**
 * @brief Ask the kernel to have app `pid` write its checkpoint image.
 *
 * The kernel sends the app APP_CONTROL "checkpoint"; with `restart` it starts
 * the image again once the app has closed. With `hold_ms` > 0 (a move, D15)
 * the app does not close: it stops where the image was taken until it is
 * told to close or to go on (fmrb_app_checkpoint_finish), and goes on by
 * itself when the kernel has not told it within hold_ms. For tools (the debug
 * server).
 * @return FMRB_OK, or FMRB_ERR_INVALID_PARAM when there is no such app.
 */
fmrb_err_t fmrb_app_checkpoint_ask(int32_t pid, bool restart, int32_t hold_ms);

/**
 * @brief What became of the last checkpoint asked of `pid`.
 *
 * `what` receives the image path (WRITTEN, HELD, CLOSED) or the reason
 * (REFUSED, CONTINUED).
 */
fmrb_app_ckpt_status_t fmrb_app_checkpoint_poll(int32_t pid, char *what, size_t what_len);

/**
 * @brief Tell a held app (FMRB_APP_CKPT_HELD) to close or to go on.
 *
 * Asked through the kernel, which holds the steps of a move; `reason` is
 * logged (why it goes on). Poll the answer with fmrb_app_checkpoint_poll
 * (CLOSED or CONTINUED).
 * @return FMRB_OK, or FMRB_ERR_INVALID_PARAM when there is no such app.
 */
fmrb_err_t fmrb_app_checkpoint_finish(int32_t pid, bool close, const char *reason);

/** The longest destination a move names (an Asterism node ID). */
#define FMRB_APP_MOVE_TO_MAX 64

/**
 * @brief Move app `pid` to another machine over Asterism (doc/checkpoint F5).
 *
 * The kernel holds the steps: it asks the destination (`to`, its Asterism
 * node ID) whether its build has the methods the app calls, has the app
 * write its image and hold, has the transfer app carry the image, and
 * closes the app once it is up there; otherwise the app goes on. For tools
 * (the debug server): poll fmrb_app_checkpoint_poll for the outcome, CLOSED
 * (`what`: where it went on) or REFUSED / CONTINUED (`what`: why not).
 * @return FMRB_OK, or FMRB_ERR_INVALID_PARAM (no such app, no destination).
 */
fmrb_err_t fmrb_app_checkpoint_move(int32_t pid, const char *to, int32_t hold_ms);

/** Result of the last image asked to be started (fmrb_app_checkpoint_restore_poll). */
typedef enum {
    FMRB_APP_RESTORE_NONE = 0,  // nothing asked
    FMRB_APP_RESTORE_PENDING,   // asked; the image is not restored yet
    FMRB_APP_RESTORE_DONE,      // restored: the app goes on (pid given)
    FMRB_APP_RESTORE_REFUSED,   // could not be started or restored (reason given)
} fmrb_app_restore_status_t;

/**
 * @brief Ask the kernel to start the checkpoint image at `path` (a .ckpt).
 *
 * The answer is in fmrb_app_checkpoint_restore_poll: DONE once the image has
 * been restored (before it goes on), REFUSED with the reason otherwise.
 */
fmrb_err_t fmrb_app_checkpoint_restore_ask(const char *path);

/** @brief What became of the image asked with fmrb_app_checkpoint_restore_ask. */
fmrb_app_restore_status_t fmrb_app_checkpoint_restore_poll(int32_t *pid, char *what, size_t what_len);

/** @brief The spawner could not start the image at `path` (fmrb_app_spawn_app). */
void fmrb_app_checkpoint_spawn_failed(const char *path, fmrb_err_t err);

/*
 * Files handed to and from a program in pieces (main/app/fmrb_app_transfer.c,
 * doc/checkpoint F2): a checkpoint image goes out of one program and into
 * another this way. A file comes in as begin / chunk ... / commit and only
 * appears under its name at the commit, so a half-sent file is never started;
 * F5 puts the same three steps behind an Asterism service, shared with the
 * wasm apps' install (doc/wasm_apps/plan.md, 4). Paths are under /tmp/ only.
 */

/**
 * @brief Start receiving a file of `size` bytes for `path` (under /tmp/).
 *
 * One file at a time: a begin drops a file that was not committed.
 * @param id receives the transfer's id, named by the chunks and the commit.
 */
fmrb_err_t fmrb_app_transfer_begin(const char *path, uint32_t size, uint32_t *id);

/** @brief The bytes at `pos` (the chunks come in order: pos is what has come). */
fmrb_err_t fmrb_app_transfer_chunk(uint32_t id, uint32_t pos, const uint8_t *data, size_t len);

/**
 * @brief All `size` bytes have come: the file appears at its path.
 * @return FMRB_ERR_INVALID_STATE when bytes are missing (the file is dropped).
 */
fmrb_err_t fmrb_app_transfer_commit(uint32_t id);

/**
 * @brief Read up to `max` bytes at `pos` of `path` (under /tmp/), handing a
 * file out in pieces. `size` receives the file's size.
 */
fmrb_err_t fmrb_app_transfer_read(const char *path, uint32_t pos, uint8_t *buf, size_t max,
                                  size_t *got, uint32_t *size);
#endif

/**
 * @brief Mark the calling task as being inside a synchronous round trip.
 *
 * Pairs with fmrb_app_sync_io_end(). Safe to call with no app context (the
 * kernel and host tasks use the same helpers), in which case it does nothing.
 */
static inline void fmrb_app_sync_io_begin(void) {
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (ctx) ctx->sync_io_depth++;
}

/**
 * @brief End the region opened by fmrb_app_sync_io_begin().
 */
static inline void fmrb_app_sync_io_end(void) {
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (ctx && ctx->sync_io_depth) ctx->sync_io_depth--;
}

/**
 * @brief Drain APP_CONTROL messages and set should_exit when a stop/exit is seen
 *
 * Non-blocking poll intended for Lua/Basic runtimes that would otherwise
 * ignore kernel messages. Any APP_CONTROL msg with cmd="stop" or cmd="exit"
 * flips ctx->should_exit so the runtime can unwind gracefully.
 *
 * @param ctx Task context (usually fmrb_current())
 * @return true if an exit has been requested (latched)
 */
bool fmrb_app_poll_exit_signal(fmrb_app_task_context_t* ctx);

/**
 * @brief Run a Spinel-compiled VM program as the body of a NATIVE task
 *
 * Builds a Spinel instance on the task's own mempool, calls the program's
 * init (which runs its main loop), and tears the instance down when it
 * returns. Only built when the kernel, desktop or editor runs on Spinel.
 *
 * @param ctx  The task context execute_native_function passes in
 * @param init  The program's Spinel ext init (Init_<program>, or a function that
 *              ends by calling it)
 * @param after Optional: runs once the program has ended and its instance is
 *              gone, while the program is still claimed (so no second
 *              instance has started yet). Not called when the program never
 *              started (refused by fmrb_app_spinel_claim, no instance).
 */
void fmrb_app_run_spinel_vm(fmrb_app_task_context_t* ctx, void (*init)(void),
                            void (*after)(void));

/**
 * @brief Claim a Spinel program for this app: one running instance per program
 *
 * A generated Spinel program (one translation unit) keeps its exception,
 * catch and break stacks, class-level ivars, constants and object pools in
 * file-scope statics, which every instance of that program shares. Two at
 * once corrupt each other (a raise in one lands on the other's jmp_buf), so a
 * second instance of a program that is already running is refused, and the
 * refusal goes to the error dialog like any other failed launch.
 *
 * @param ctx     The app that wants to run the program
 * @param program Identifies the program (the init its task runs)
 * @return FMRB_OK when claimed, FMRB_ERR_BUSY when another app runs it
 */
fmrb_err_t fmrb_app_spinel_claim(fmrb_app_task_context_t* ctx, const void* program);

/**
 * @brief Give the program claimed with fmrb_app_spinel_claim back
 *
 * Called once the instance has been torn down. A forced kill, which never
 * gets there, has destroy_vm clear the claim instead.
 */
void fmrb_app_spinel_release(fmrb_app_task_context_t* ctx);

/**
 * @brief Latch should_exit if this message is a stop/exit APP_CONTROL request
 *
 * For runtimes that read the app queue themselves: a loop that drains the queue
 * looking for HID events must hand every other message here, or a kernel stop
 * request is dropped and only a forced kill can end the app.
 *
 * Takes the message fields rather than fmrb_msg_t so this header keeps its
 * current (message-free) dependencies.
 *
 * @param ctx Task context (usually fmrb_current())
 * @param msg_type Message type as received (FMRB_MSG_TYPE_*)
 * @param payload Message payload
 * @param size Payload size in bytes
 * @return true if this message was an exit request
 */
bool fmrb_app_note_control_payload(fmrb_app_task_context_t* ctx, uint8_t msg_type,
                                   const uint8_t* payload, uint32_t size);

void* fmrb_app_get_current_est(void);
void fmrb_app_set_current_est(void* est);

int32_t fmrb_app_get_window_list(fmrb_window_info_t* list, int32_t max_count);

/**
 * @brief A number that changes whenever a window's place changes
 *
 * Bumped by every path that moves a window: the kernel's (drag, window
 * operations) and an app's own (FmrbApp#set_window_position, which writes
 * its context without the kernel). The kernel keeps a copy of the window
 * list and compares this to know that copy is out of date.
 */
uint32_t fmrb_app_window_list_gen(void);

/**
 * @brief Note that a window's place changed outside fmrb_app_update_window_position
 *
 * For the runtimes' set-position calls, which write the context directly.
 */
void fmrb_app_window_moved(void);

/*
 * Hit shapes of frameless windows (doc/frameless_window/ W3b). An app with
 * window_frame = "none" may declare which parts of its window take a press;
 * the kernel's hit test lets a press elsewhere through to what is behind.
 * Without a declaration the window is hit by its rectangle.
 *
 * The declaration is a byte string of entries, little endian, each one
 * FMRB_HIT_ENTRY_HDR bytes:
 *   [0]     kind: FMRB_HIT_KIND_RECT or FMRB_HIT_KIND_MASK, OR'd with
 *           FMRB_HIT_HIDDEN when the entry takes no press for now
 *   [1]     scale: pixels per mask cell (1..255; 1 for a rectangle)
 *   [2..5]  x, y (int16): top-left, window-relative pixels
 *   [6..9]  w, h (uint16): pixels for a rectangle, cells for a mask
 *   [10..11] sprite instance id (uint16), 0 when the entry is not a sprite's
 * A mask entry is followed by h rows of (w + 7) / 8 bytes, the leftmost cell
 * in the most significant bit; a set bit takes a press. The whole string is
 * at most FMRB_HIT_SHAPE_MAX bytes. It is kept in PSRAM, one per app slot.
 */
#define FMRB_HIT_SHAPE_MAX   2048
#define FMRB_HIT_ENTRY_HDR   12
#define FMRB_HIT_KIND_RECT   1
#define FMRB_HIT_KIND_MASK   2
#define FMRB_HIT_HIDDEN      0x80

/**
 * @brief Declare (or with len 0 withdraw) the hit shape of an app's window
 *
 * @param pid  App slot
 * @param data Entries as described above (copied)
 * @param len  Byte length; 0 goes back to the window's rectangle
 * @return FMRB_OK, or FMRB_ERR_INVALID_PARAM for a malformed or too long string
 */
fmrb_err_t fmrb_app_set_hit_shape(uint8_t pid, const uint8_t *data, size_t len);

/**
 * @brief Move (and show or hide) the entries of a sprite in the hit shape
 *
 * Every entry whose sprite id is sprite_id is moved to (x, y) and marked
 * hidden unless visible. Cheap: no round trip, one walk of the entries.
 *
 * @return true when an entry was found
 */
bool fmrb_app_hit_shape_place_sprite(uint8_t pid, uint16_t sprite_id,
                                     int16_t x, int16_t y, bool visible);

/**
 * @brief Whether a press at window-relative (x, y) hits the app's window
 *
 * For the kernel's hit test. A framed window, or a frameless one that has
 * declared nothing, is hit everywhere in its rectangle (true). A frameless
 * window with a declaration is hit only inside the union of its visible
 * entries. Reads the declaration only; nothing goes to the drawing side.
 */
bool fmrb_app_window_hit_at(uint8_t pid, int16_t x, int16_t y);

fmrb_err_t fmrb_app_bring_to_front(uint8_t pid);
fmrb_err_t fmrb_app_update_window_position(uint8_t pid, uint16_t x, uint16_t y);
fmrb_err_t fmrb_app_update_window_size(uint8_t pid, uint16_t width, uint16_t height);

/**
 * @brief Switch a running app between windowed and fullscreen.
 *
 * Updates the context flags and window geometry, retargets the canvas's active
 * area and tells the app (a "resize" control message carrying the new mode), all
 * without respawning it. Does not require a resizable window.
 *
 * @param pid    App slot id
 * @param on     true = fullscreen, false = windowed
 * @param width  New window width (display size when going fullscreen)
 * @param height New window height
 * @return FMRB_OK, or an error when the slot is free/headless
 */
fmrb_err_t fmrb_app_set_fullscreen(uint8_t pid, bool on, uint16_t width, uint16_t height);

/**
 * @brief Ask the display for the screen a fullscreen app is shown on while it
 *        is the fullscreen top, or give the base screen back
 *        (doc/fullscreen_hires/, doc/modern_resolution/).
 *
 * Sends SET_SCREEN_MODE with the app's main canvas as the owner. The display
 * holds the previous picture until that canvas presents at the new size, and
 * returns to the base mode by itself if the canvas is deleted or hidden.
 * Resizing the canvas is the caller's job (fmrb_app_set_fullscreen with the
 * same size); the order is: entering, this first and then the resize;
 * leaving, the resize first and then this with 0 x 0.
 *
 * The Modern display task knows the command, and so does graphics-audio's
 * Linux build (the Modern simulator). On other builds (Retro, the Retro
 * simulator) nothing is sent and FMRB_ERR_NOT_SUPPORTED returns.
 *
 * @param pid    App slot id (its main canvas becomes the owner)
 * @param width  the size fmrb_app_screen_mode_size gave, 0 for the base screen
 * @param height the size fmrb_app_screen_mode_size gave, 0 for the base screen
 * @return FMRB_OK, FMRB_ERR_NOT_SUPPORTED, or an error for a free/headless slot
 */
fmrb_err_t fmrb_app_set_screen_mode(uint8_t pid, uint16_t width, uint16_t height);

/**
 * @brief The screen the display switches to while an app with these
 *        fullscreen_flags is the fullscreen top, if it switches at all.
 *
 * Two cases, both on Modern's screens (FMRB_MODERN_STD_* / _HIGH_*):
 * - the base screen is 426x240 and the app has FMRB_FULLSCREEN_HIRES: 640x360
 *   (doc/fullscreen_hires/). On the builds whose display is the Modern display
 *   task in the same process (FMRB_HAS_LOCAL_DISPLAY, FMRB_PLATFORM_HOSTED),
 *   and on the Modern simulator.
 * - the base screen is 640x360 and the app has neither FMRB_FULLSCREEN_HIRES
 *   nor FMRB_FULLSCREEN_ANY_SIZE: 426x240, the screen it was laid out for
 *   (doc/modern_resolution/, R1b). Only where fmrb_app_high_screen_switches_down
 *   says so (the Modern boards, the Modern simulator and the native machine's
 *   fixed 640x360 form; not the browser's 640x360 page).
 * On the Modern simulator only when its graphics-audio said in the
 * INIT_DISPLAY ACK that it knows SET_SCREEN_MODE
 * (FMRB_LINK_DISPLAY_CAP_SCREEN_MODE). False everywhere else (Retro, the
 * Retro simulator): the kernel keeps the usual fullscreen.
 *
 * @param flags       the app's fullscreen_flags (FMRB_FULLSCREEN_*)
 * @param[out] width  the screen's width when true (may be NULL)
 * @param[out] height the screen's height when true (may be NULL)
 * @return true if the display switches for such an app
 */
bool fmrb_app_screen_mode_size(uint8_t flags, uint16_t *width, uint16_t *height);

/**
 * @brief Whether the base screen is Modern's 640x360 and a fullscreen app
 *        laid out for 426x240 gets that screen switched in while it is on top.
 *
 * True where Modern's resolution is chosen (FMRB_MODERN_RESOLUTIONS: the
 * Modern boards and the Modern simulator) and on the native machine whose
 * screen.form is "640x360" (as on the P4-Nano). False on the browser's
 * 640x360 page and the native compositor's output, where every fullscreen
 * app takes the screen as it is.
 */
bool fmrb_app_high_screen_switches_down(void);

/**
 * @brief fmrb_app_screen_mode_size with app pid's fullscreen_flags.
 * @return false for a free slot too
 */
bool fmrb_app_pid_screen_mode_size(uint8_t pid, uint16_t *width, uint16_t *height);

/**
 * @brief The size a fullscreen window gets, for an app's fullscreen_flags.
 *
 * The screen fmrb_app_screen_mode_size switches to where it does, else
 * fmrb_kernel_fullscreen_size -- but on the native compositor's wider screen
 * (doc/linux_native L9e) a FMRB_FULLSCREEN_HIRES app gets 640x360 where the
 * screen holds it, and the whole screen with FMRB_FULLSCREEN_ANY_SIZE too.
 */
void fmrb_app_fullscreen_size_for(uint8_t flags, uint16_t *width, uint16_t *height);

/**
 * @brief fmrb_app_fullscreen_size_for with app pid's fullscreen_flags.
 * @return false for a free slot (width and height are then the plain
 *         fullscreen size)
 */
bool fmrb_app_fullscreen_size(uint8_t pid, uint16_t *width, uint16_t *height);

/**
 * @brief Whether canvas_id is the main canvas of a fullscreen app (the
 *        native compositor's view, doc/linux_native L9e; the display's base
 *        screen rule, doc/modern_resolution R1b). Takes no lock: the display
 *        task asks it.
 */
bool fmrb_app_canvas_fullscreen(uint16_t canvas_id);

/**
 * @brief Whether canvas_id is one of the extra canvases (create_canvas) of the
 *        app whose main canvas is main_canvas_id: the display shows them with
 *        the owner of a switched screen (doc/modern_resolution R1b). Takes no
 *        lock: the display task asks it.
 */
bool fmrb_app_canvas_extra_of(uint16_t main_canvas_id, uint16_t canvas_id);

// Last error info (stored in PSRAM static buffer)
const char* fmrb_app_get_last_error_name(void);
// Where the last error was: the Ruby file and the line (doc/error_jump), "" and
// 0 when it has no place. The path is a virtual one, as an app opens it.
const char* fmrb_app_get_last_error_path(void);
int fmrb_app_get_last_error_line(void);
const char* fmrb_app_get_last_error_msg(void);

// Log every live VM's pool occupancy (estalloc used/free/fragmentation), one
// line per app. Each mruby VM and each Spinel instance owns a fixed mempool and
// dies with sp_oom_die / an allocation failure when it fills, so the headroom is
// only visible if it is printed: pair this with fmrb_task_dump_status(), whose
// IRAM/PSRAM totals say nothing about the per-pool budgets.
void fmrb_app_dump_vm_pools(void);

/**
 * @brief Build one note_on / note_off message for the kernel's audio handler
 *
 * The bytes are exactly what MessagePack.pack writes for the equivalent Hash,
 * so the kernel cannot tell which language sent them. Every guest binding uses
 * this rather than building the map itself; a note in a stream (a MIDI song
 * sends one every few milliseconds) then allocates nothing at all.
 *
 * @param buf Destination, at least FMRB_APP_AUDIO_NOTE_MSG_MAX bytes
 * @return Number of bytes written
 */
size_t fmrb_app_build_audio_note_msg(uint8_t *buf, bool on, int32_t ch,
                                     int32_t freq, int32_t vol, int32_t duty,
                                     int32_t sweep);

/** Longest message fmrb_app_build_audio_note_msg writes. */
#define FMRB_APP_AUDIO_NOTE_MSG_MAX 96

/**
 * @brief Build and send one note message on behalf of src_pid
 *
 * Safe from any task context: it touches nothing but a stack buffer and the
 * kernel's message queue, so the MIDI scheduler can call it from a timer where
 * entering a VM is not allowed. Pass timeout_ms 0 where blocking is not
 * allowed.
 *
 * @return fmrb_err_t as int (0 on success)
 */
int fmrb_app_send_audio_note(int src_pid, bool on, int channel, int freq,
                             int volume, int duty, int sweep,
                             unsigned int timeout_ms);
