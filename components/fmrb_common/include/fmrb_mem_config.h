#pragma once

#include <stdint.h>   // fmrb_mem_handle_t

// One pool per user app slot, so the slot count is the app ceiling.
#include "fmrb_limits.h"

#define FMRB_USER_APP_COUNT FMRB_MAX_USER_APPS

enum FMRB_MEM_POOL_ID{
    POOL_ID_SYSTEM = 0,
    POOL_ID_KERNEL,
    POOL_ID_SYSTEM_APP,
    POOL_ID_SYSTEM_OVERLAY,
    // The ordinary user app pools, one id per user app slot. How many of them a
    // build actually uses is FMRB_USER_APP_POOL_COUNT below (all of them, or
    // one on the S3); the first FMRB_USER_APP_STATIC_POOL_COUNT are reserved
    // statically and the rest are taken from PSRAM the first time an app lands
    // in them (see fmrb_mempool_reserve). Reserving all of them statically
    // would put 7.3 MB of the Retro machine's 8 MB PSRAM into .bss whether or
    // not anyone ever runs five apps, which is most of what is left after the
    // editor document and /tmp arenas.
    //
    // The ids are the same on every build (only FMRB_MAX_APPS moves them, and
    // the builds that raise it pass it everywhere); which ones have memory
    // behind them is up to fmrb_mempool.c. The mrbgem ports include this
    // header without the machine defines, so the layout must not depend on
    // them.
    POOL_ID_USER_APP0,
    POOL_ID_USER_APP1,
    POOL_ID_USER_APP2,
    POOL_ID_USER_APP3,
    POOL_ID_USER_APP4,
    // A build that raises FMRB_MAX_APPS (the web one does) gets the remaining
    // slots as unnamed ids in the same run; nothing refers to them singly, so
    // only the end of the run has a name. fmrb_mempool.c asserts that the five
    // named ones still fit inside it.
    POOL_ID_USER_APP_LARGE = POOL_ID_USER_APP0 + FMRB_USER_APP_COUNT,
    // The large pools (large_memory = 1): a run of ids as long as the ordinary
    // one, of which a build uses the first FMRB_USER_APP_LARGE_POOL_COUNT (two
    // on the boards and the simulation, one per app slot on the hosted
    // builds). Matched as the range [POOL_ID_USER_APP_LARGE,
    // POOL_ID_USER_APP_LARGE_END); like the ordinary run, its length does not
    // depend on the machine defines.
    POOL_ID_USER_APP_LARGE_LAST = POOL_ID_USER_APP_LARGE + FMRB_USER_APP_COUNT - 1,
    // Editor document arena (picoruby-fmrb-editor-core). Deliberately its own
    // pool: the document must not sit in the app's 500KB mruby pool (it would
    // cap the file size and feed the GC's malloc accounting) nor in the shared
    // 500KB SYSTEM pool (that is the drivers' wallet, and a 1MB document does
    // not fit in it at all).
    POOL_ID_EDITOR_DOC,
    // /tmp RAM filesystem arena (doc/multivm_app/plan.md 3.1). Its own pool for
    // the same reasons as the editor document: a file written by one app must
    // not be charged to that app's mruby pool (it would die with the app and
    // cap the file size), and the shared SYSTEM pool is the drivers' wallet.
    POOL_ID_TMPFS,
    POOL_ID_LOG_BUFFER,
    POOL_ID_MAX
};

// One past the last large pool id. The ids exist on every build; a build
// with fewer large pools leaves the rest without memory (fmrb_mempool.c).
#define POOL_ID_USER_APP_LARGE_END (POOL_ID_USER_APP_LARGE_LAST + 1)

typedef int8_t fmrb_mem_handle_t;

//SRAM
#define FMRB_MEM_POOL_SIZE_HAL_FILE (1*1024)


//PSRAM
#define FMRB_MEM_POOL_SIZE_SYSTEM (500*1024) //for system functions
// The same 64-bit rule as the pools below, for the all-mruby kernel: on a
// 64-bit Linux build (the simulation, the native program) it sat at 506 KB of
// these 500 KB right after boot, and the next method added to the kernel
// failed its boot with NoMemoryError (doc/linux_native/report/l4.md). The
// devices and the browser build (wasm32) have the 32-bit object model and
// keep 500 KB; the Spinel kernel uses a third of it.
#if defined(CONFIG_IDF_TARGET_LINUX) && UINTPTR_MAX > 0xFFFFFFFFu
#define FMRB_MEM_POOL_SIZE_KERNEL (1024*1024)
#else
#define FMRB_MEM_POOL_SIZE_KERNEL (500*1024)
#endif
// 64-bit Linux doubles object headers/pointers vs 32-bit ESP32, so the same
// desktop has ~2x the live set on Linux; sizing both alike is inaccurate. The
// ESP32 800KB stays put pending 32-bit measurement + sp_gc_hdr slimming.
#ifdef CONFIG_IDF_TARGET_LINUX
#define FMRB_MEM_POOL_SIZE_SYSTEM_APP (1536*1024)  /* 64-bit object model ~2x + headroom */
#elif defined(FMRB_HW_FAMILY_MODERN)
// 800KB was an S3 number and the desktop has outgrown it the same way the
// service host outgrew its 500KB below. Measured on a NARYA v4: the desktop
// sits at 549KB of 800KB before anything happens (the compiled irep of a
// 213KB script is most of it), and a launcher rescan takes it to 632KB --
// 77%, where it stays. At that occupancy the collector thrashes: a full
// GC.start costs 0.27 s when the heap has room, but the burst at the end of
// a rescan cost 8.8 SECONDS of collection, during which the desktop sends
// nothing and looks dead. Twice it went over the edge and the task ended
// with no exception at all -- the same silent death the tts service had.
// Modern has 32MB of PSRAM with 12MB free; this is the cheapest fix there is.
//
// All of that is the mruby desktop, whose code lives in the pool. The Spinel
// desktop (FMRB_APP_ENGINE_DESKTOP=spinel, Modern's default since 2026-12-10)
// keeps its code in flash: in the Modern sim it sits at about 300 KB of the
// pool where the mruby one sat at 864 KB, and its peak right after a
// launcher rescan is in doc/archive/launcher_curation/report/l5b.md. The sim is the
// 64-bit object model, about twice the device's, and Retro runs the same
// Spinel desktop in 800 KB. 1,024 KB keeps the 70% rule (the collector
// thrashes above it, see above) with room to spare; a build with the mruby
// desktop gets the 1,536 KB back by itself.
#if defined(FMRB_APP_ENGINE_DESKTOP_SPINEL)
#define FMRB_MEM_POOL_SIZE_SYSTEM_APP (1024*1024)
#else
#define FMRB_MEM_POOL_SIZE_SYSTEM_APP (1536*1024)
#endif
#else
#define FMRB_MEM_POOL_SIZE_SYSTEM_APP (800*1024)
#endif
#define FMRB_MEM_POOL_SIZE_SYSTEM_OVERLAY (500*1024)
// Same 64-bit rule as SYSTEM_APP above: the identical script costs about
// twice the pool on 64-bit Linux (doubled headers and pointers, and the
// compile peak doubles with them -- a 23 KB source that fits the device's
// 500 KB aborted the sim). 2x plus headroom; host RAM is not scarce. The
// browser build (wasm32) has the device's object model and Modern's sizes
// (doc/rack_server N11a): it was 1.5 times them, looser than the devices.
#if defined(CONFIG_IDF_TARGET_LINUX) && UINTPTR_MAX > 0xFFFFFFFFu
#define FMRB_MEM_POOL_SIZE_USER_APP (1536*1024)
#define FMRB_MEM_POOL_SIZE_USER_APP_LARGE (3072*1024)
#elif defined(FMRB_HW_FAMILY_MODERN) || defined(CONFIG_IDF_TARGET_LINUX)
// Modern has 32MB of PSRAM and was using two of them. 500KB was an S3 number,
// and the service host has outgrown it: every resident service shares one VM,
// and compiling one more of them (the tts service) ran the pool dry at 90%
// full -- the host died during require with no exception to show for it.
#define FMRB_MEM_POOL_SIZE_USER_APP (1024*1024)
#define FMRB_MEM_POOL_SIZE_USER_APP_LARGE (2048*1024)
#elif defined(FMRB_HW_FAMILY_MINI)
#define FMRB_MEM_POOL_SIZE_USER_APP (500*1024)
#define FMRB_MEM_POOL_SIZE_USER_APP_LARGE (1024*1024)
#else
// Retro: 32 KB over the 500 KB the other S3 boards keep. mruby's own gems
// (enum-ext, hash-ext, data, struct, fiber, enumerator ...) put a fresh VM
// 7.7 KB higher, and the Board Tour then ran at 71% of 500 KB, past the 70%
// where the collector starts to churn; 532 KB puts it back at 67%
// (doc/picoruby_sync/report/y5.md 4, 8.1). Every S3 pool is static, so this
// is 32 KB of the 1.2 MB of PSRAM heap left with three apps open, and the
// number of apps and the large pools stay as they are (report/y5b.md).
#define FMRB_MEM_POOL_SIZE_USER_APP (532*1024)
#define FMRB_MEM_POOL_SIZE_USER_APP_LARGE (1024*1024)
#endif
// Editor document arena. 1MB holds a ~700KB source file with the line index and
// the per-line highlight cache; PSRAM headroom is 3.2MB on S3 and >20MB on P4.
#define FMRB_MEM_POOL_SIZE_EDITOR_DOC (1024*1024)

// /tmp RAM filesystem. 512KB is what the S3 can spare: PSRAM headroom there is
// 3.2MB and the editor document arena already claims 1MB of it.
//
// Modern gets 2MB. The workload that asked for it is spoken audio: the tts
// service caches what it has said, and a couple of seconds of speech is
// 200KB. That belongs in RAM rather than on the flash -- a machine that talks
// would otherwise rewrite its filesystem all day, and the internal flash is
// both small and finite. 2MB holds about ten phrases; a phrase that no longer
// fits is synthesised again. It was 8MB until the app pages
// (doc/vm_mem_pages) needed the PSRAM: an app that grows takes its pages from
// what is left, and the 6MB given back lets one app reach its page limit.
#ifdef FMRB_HW_FAMILY_MODERN
#define FMRB_MEM_POOL_SIZE_TMPFS (2048*1024)
#define FMRB_TMPFS_CAPACITY_BYTES (1984*1024)
#else
#define FMRB_MEM_POOL_SIZE_TMPFS (512*1024)
#define FMRB_TMPFS_CAPACITY_BYTES (448*1024)
#endif
// Where the editor document and /tmp pools are not static. Modern and the
// Linux builds take them from PSRAM (the host's heap) the first time they are
// used -- the editor when it opens a document, /tmp when a file first needs
// bytes -- through fmrb_mempool_reserve, and keep them: 3 MB of PSRAM that a
// machine nobody edits on and nothing writes /tmp on never gives up
// otherwise (doc/psram_lazy). The S3 boards keep them static: their PSRAM
// heap is small enough that a pool asked for late may not be there.
#if defined(CONFIG_IDF_TARGET_LINUX) || defined(FMRB_HW_FAMILY_MODERN)
#define FMRB_MEM_LAZY_DOC_TMPFS 1
#endif

// The capacity is the bytes of file content /tmp will hand out. The gap to the
// pool size covers allocator headers and the per-file growth slack, so a write
// is refused with ENOSPC while the arena still has room -- failing mid-write is
// much harder for an app to survive than being told "full" before anything
// moved.

#define FMRB_MEM_POOL_SIZE_LOG_BUFFER (128*1024)

// A firmware without the desktop (FMRB_DESKTOP=0) never gives the two
// system pools to anything: the desktop is the only system app, and nothing
// is started in the overlay slot. One without the editor (FMRB_EDITOR=0)
// never opens the document arena. These are the Mini boards' defaults
// (AtomS3R, StickS3, StopWatch), and the pools are static PSRAM on the S3,
// so they are kept at the token size the StopWatch has booted with since
// doc/stopwatch_timer W1: about 2.2 MB of PSRAM back on the AtomS3R and the
// StickS3 (doc/headless_s3/report/ms3.md). The defines come from
// components/fmrb_mem/CMakeLists.txt, the one component that uses the sizes.
#if defined(FMRB_NO_DESKTOP)
#undef FMRB_MEM_POOL_SIZE_SYSTEM_APP
#define FMRB_MEM_POOL_SIZE_SYSTEM_APP (32*1024)
#undef FMRB_MEM_POOL_SIZE_SYSTEM_OVERLAY
#define FMRB_MEM_POOL_SIZE_SYSTEM_OVERLAY (32*1024)
#endif
#if defined(FMRB_NO_EDITOR)
#undef FMRB_MEM_POOL_SIZE_EDITOR_DOC
#define FMRB_MEM_POOL_SIZE_EDITOR_DOC (32*1024)
#endif

// The M5Stack StopWatch (doc/stopwatch_timer) runs one app and nothing
// beside it: the Spinel kernel and the startup app, or in setup mode the
// kernel alone (no desktop, overlay, editor or services; WiFi off). The S3
// sizes above leave it 1.4 MB of its 8 MB PSRAM as heap, too little for the
// panel's frame buffer (438 KB) and the app's canvas together. So the pools
// it never uses are kept at a token size (the desktop's and the editor's by
// the rule above), and the app pools are sized from
// what was measured on the board (doc/stopwatch_timer/report/w1.md):
//   kernel  peak 133 KB -> 256 KB (52%, under the collector's 70%)
//   timer   peak 334 KB -> the ordinary 500 KB pool (67%)
// One large pool of the same 500 KB stays: an app restarted by the retries
// takes it if the old one has not handed the ordinary pool back yet. A
// larger app (large_memory) does not fit on this board.
#if defined(FMRB_HW_STOPWATCH)
#undef FMRB_MEM_POOL_SIZE_KERNEL
#define FMRB_MEM_POOL_SIZE_KERNEL (256*1024)
#undef FMRB_MEM_POOL_SIZE_USER_APP_LARGE
#define FMRB_MEM_POOL_SIZE_USER_APP_LARGE (500*1024)
#undef FMRB_MEM_POOL_SIZE_TMPFS
#define FMRB_MEM_POOL_SIZE_TMPFS (64*1024)
#undef FMRB_TMPFS_CAPACITY_BYTES
#define FMRB_TMPFS_CAPACITY_BYTES (48*1024)
#endif

// Which user app pools a build uses, and how many of them exist before anyone
// asks. A pool is handed to an app at spawn and given back when its slot is
// freed; it is not tied to the slot number (main/app/fmrb_app.c,
// pick_user_pool).
//
// The S3 boards (Retro and the headless ones) have one ordinary pool and two
// large ones, all static: 2.5 MB of PSRAM, as before, but laid out for the
// apps they run now. Asterism's gems leave a VM about 300 KB used before it
// loads anything, so the transfer app (large_memory = 1) needs a large pool
// for as long as Asterism is in use; with two of them a second big app still
// fits. An app without large_memory takes the ordinary pool and, when that is
// busy, a free large one, so three apps run at once when nothing needs a large
// pool. Three is also the ceiling: nothing is allocated on demand.
//
// Everywhere else (Modern, the simulation, the hosted builds) there is one
// ordinary pool per user app slot -- the first three static, the rest
// allocated on first use and then kept (see fmrb_mempool_reserve): allocating
// and freeing 500 KB blocks over a long session is how a PSRAM heap gets
// fragmented -- and large pools that are taken the same way: the first is
// static, the others come from PSRAM (the host's heap) the first time an app
// needs one, and are kept.
//
// One large pool was not enough there either: a machine that takes files in
// (or has Send to on) keeps the transfer app up from boot, and with a single
// large pool every other large_memory app (the mahjong table, the shooter)
// was then refused with FMRB_ERR_FAILED. So Modern and the simulation have
// two. (Modern, the simulation and the hosted builds have them as pages of
// one arena, where the static counts below do not apply: see the end of this
// file.) The hosted builds (the native program
// and the browser one) run on a machine whose memory is not the limit, so
// there every app slot may have a large pool.
#if !defined(CONFIG_IDF_TARGET_LINUX) && !defined(FMRB_HW_FAMILY_MODERN)
#define FMRB_USER_APP_POOL_COUNT 1
#define FMRB_USER_APP_STATIC_POOL_COUNT 1
#if defined(FMRB_HW_STOPWATCH)
#define FMRB_USER_APP_LARGE_POOL_COUNT 1
#define FMRB_USER_APP_LARGE_STATIC_POOL_COUNT 1
#else
#define FMRB_USER_APP_LARGE_POOL_COUNT 2
#define FMRB_USER_APP_LARGE_STATIC_POOL_COUNT 2
#endif
#else
#define FMRB_USER_APP_POOL_COUNT FMRB_USER_APP_COUNT
#define FMRB_USER_APP_STATIC_POOL_COUNT 3
#ifdef FMRB_PLATFORM_HOSTED
#define FMRB_USER_APP_LARGE_POOL_COUNT FMRB_USER_APP_COUNT
#else
#define FMRB_USER_APP_LARGE_POOL_COUNT 2
#endif
#define FMRB_USER_APP_LARGE_STATIC_POOL_COUNT 1
#endif

// Paged app pools (doc/vm_mem_pages). The user app pools of Modern, the
// simulation and the hosted builds (the browser and the native program) are
// not memory of their own: each is a run of pages of one arena, taken when
// an app is given the pool and handed back when its slot is free again
// (components/fmrb_mem/fmrb_mempool.c, fmrb_mempage.c). An ordinary pool is
// one page and a large one two, so the sizes and the number of apps are what
// they were; on Modern and the simulation the arena is every pool at once
// (9 pages), which on Modern is 4 MB more at boot than the 5 MB of static
// pools it replaces -- what the on-demand pools came to after a while anyway
// (doc/vm_mem_pages/report/p2.md).
//
// A running mruby or Spinel VM that has run out of its pool, after its
// collector has had its go, is given one more page (fmrb_mempool_grow), up to
// FMRB_MEM_APP_MAX_PAGES (.app.toml max_pages changes it, up to
// FMRB_MEM_APP_PAGE_CAP). A page leaves the arena only while the free pages
// still hold every app the free slots could start (two pages for each free
// large pool); otherwise, and when the arena is short of a run at a launch,
// a page is taken from PSRAM (the host's heap) and kept, up to
// FMRB_MEM_MAX_PAGES and while PSRAM keeps FMRB_MEM_PSRAM_KEEP for the rest
// of the machine. One allocation is still at most a page (the VM's own pool).
//
// The page is 1.5 MB on 64-bit Linux (the simulation, the native program),
// the counterpart of Modern's 1 MB, so that a page count means the same on
// all of them; the browser build (wasm32) has Modern's 1 MB. The S3 boards
// (Retro) are not paged.
//
// The hosted builds (doc/rack_server N11a) have a slot count of 28 and a
// large pool per slot, so their arena is not every pool at once: it is
// Modern's 9 pages, taken from the heap at the first launch, and the rest
// come from the heap as they are needed. What they keep for the rest of the
// machine is not PSRAM but the host's memory (FMRB_MEM_HOST_KEEP): the
// browser's wasm memory up to its maximum (1 GB, wasm/CMakeLists.txt), the
// native program's available memory (/proc/meminfo). Only there may an app
// grow without a page limit (.app.toml unlimited_memory = 1); it stops at that
// reserve or at the end of the page table, with NoMemoryError, rather than
// take the browser's page down with it (wasm cannot run past its memory).
#if defined(CONFIG_IDF_TARGET_LINUX) || defined(FMRB_HW_FAMILY_MODERN)
#define FMRB_MEM_PAGED_APP_POOLS 1
#if defined(CONFIG_IDF_TARGET_LINUX) && UINTPTR_MAX > 0xFFFFFFFFu
#define FMRB_MEM_PAGE_SIZE (1536*1024)
#else
#define FMRB_MEM_PAGE_SIZE (1024*1024)
#endif
#define FMRB_USER_APP_PAGES 1
#define FMRB_USER_APP_LARGE_PAGES 2
// The default page limit of an app, and the most .app.toml max_pages may
// ask for (doc/vm_mem_pages/report/p2.md, p4.md).
#define FMRB_MEM_APP_MAX_PAGES 6
#define FMRB_MEM_APP_PAGE_CAP 16
#ifdef FMRB_PLATFORM_HOSTED
#define FMRB_MEM_ARENA_PAGES 9
// The page table (fmrb_mempage.h's FMRB_MEMPAGE_MAX_PAGES on these builds):
// every page of the browser's 1 GB; 1.5 GB of pages on the native program.
#define FMRB_MEM_MAX_PAGES 1024
#define FMRB_MEM_ARENA_FROM_HEAP 1
#if defined(FMRB_PLATFORM_EDGE)
// The edge build's whole wasm memory is 100 MB (edge/CMakeLists.txt), and the
// host counts it and the JavaScript side together (doc/cloudflare/plan.md).
#define FMRB_MEM_HOST_KEEP ((size_t)16*1024*1024)
#elif defined(__EMSCRIPTEN__)
// Of the wasm memory's maximum: the page's own buffers, images and the rest
// of the firmware's heap live in the same memory.
#define FMRB_MEM_HOST_KEEP ((size_t)128*1024*1024)
#else
// Of the host's available memory: an eighth of its total, at most 512 MB
// (a board with 512 MB keeps 64 MB).
#define FMRB_MEM_HOST_KEEP ((size_t)512*1024*1024)
#define FMRB_MEM_HOST_KEEP_SHARE 8
#endif
#else
#define FMRB_MEM_ARENA_PAGES (FMRB_USER_APP_POOL_COUNT * FMRB_USER_APP_PAGES + \
                              FMRB_USER_APP_LARGE_POOL_COUNT * FMRB_USER_APP_LARGE_PAGES)
// Provisional limits (doc/vm_mem_pages/report/p2.md).
#define FMRB_MEM_MAX_PAGES 16
#define FMRB_MEM_PSRAM_KEEP (2048*1024)
#endif
#endif
