// What a VM sets up only when an app first names it (doc/lazy_gem_init,
// doc/followups_2026_12 X2):
//
// - the gems the build marks lazy_init (lib/upstream/family_mruby.gembox):
//   left out of mrb_open() and initialized by mrb_gem_init_by_name() when a
//   name of theirs is first looked up
// - the mrblib groups of this gem (mrbgem.rake's lazy_groups): the sprites,
//   the tile maps and FmrbUI's tabs, loaded from their read-only ireps
//
// Module#const_missing is where a name that is not there arrives from any
// scope (a constant in a method, Foo::TileMap, Object.const_get), so it sets
// up what the name belongs to and answers the constant; any other name goes
// on to mruby's NameError. A nested name (Asterism::ROS, MIDI::MML,
// Fmrb::Fft) is reached through its outer name, which is one of the table's.
//
// `module Asterism` / `class SpriteImage` in Object does not look the name
// up through const_missing: mruby asks mrb_fmrb_lazy_define first
// (lib/upstream/patch/mruby/mruby-lazy-define.patch), which sets the name up
// the same way, so the app reopens the gem's module instead of making an
// empty one that hides it.
//
// What an app sees: the constants work as before from the first use on.
// Before it, defined?(Asterism) is nil (no app asks), and
// Object.const_defined?(:Asterism) is true: it sets up the gems of a lazy
// gem's name and answers again (the shell, avatar and the transfer pieces
// ask that before they use Asterism and MbedTLS). Of the sprite and tile map
// names it says whether they are loaded, as it did (FmrbApp asks that of
// SpriteImage when an app is restored, without loading it).
//
// One gem is first used through a method: picoruby-json defines to_json for
// every object (Object includes JSON::GeneratorMethods). Kernel#to_json
// stands for it until then: it initializes the gem, whose module then comes
// before Kernel in every object's lookup, and calls the real one.

#include <string.h>
#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/error.h>
#include <mruby/proc.h>
#include <mruby/string.h>
#include <mruby/variable.h>
#include <mruby/presym.h>
#include <mruby/internal.h>

void fmrb_lazy_mrblib_sprite(mrb_state *mrb);
void fmrb_lazy_mrblib_tilemap(mrb_state *mrb);
void fmrb_lazy_mrblib_uitabs(mrb_state *mrb);
// Each group's top-level proc (generated beside its loader, mrbgem.rake)
extern const struct RProc *const fmrb_lazy_mrblib_sprite_top;
extern const struct RProc *const fmrb_lazy_mrblib_tilemap_top;
extern const struct RProc *const fmrb_lazy_mrblib_uitabs_top;
void fmrb_lazy_mrblib_init(mrb_state *mrb);
void fmrb_lazy_gems_init_all(mrb_state *mrb);
void mrb_fmrb_lazy_define(mrb_state *mrb, mrb_sym name);

typedef void (*lazy_loader_t)(mrb_state *mrb);

// The mrblib groups.
enum { L_SPRITE, L_TILEMAP, L_UITABS, L_COUNT, L_NONE = -1 };

static const lazy_loader_t lazy_loaders[L_COUNT] = {
    fmrb_lazy_mrblib_sprite, fmrb_lazy_mrblib_tilemap, fmrb_lazy_mrblib_uitabs,
};

// The names each group defines in Object. A group with fewer names repeats
// its last one (the tabs: FmrbUITabs, which FmrbUI#tabs names).
#define L_NAMES 3
static mrb_sym lazy_group_name(int group, int i)
{
    static const mrb_sym names[L_COUNT][L_NAMES] = {
        { MRB_SYM(FmrbSpriteLimits), MRB_SYM(SpriteImage), MRB_SYM(SpriteInstance) },
        { MRB_SYM(TileSheet), MRB_SYM(TileMap), MRB_SYM(TileRing) },
        { MRB_SYM(FmrbUITabs), MRB_SYM(FmrbUITabs), MRB_SYM(FmrbUITabs) },
    };
    return names[group][i];
}

static int lazy_group_of(mrb_sym name)
{
    for (int g = 0; g < L_COUNT; g++) {
        for (int i = 0; i < L_NAMES; i++) {
            if (lazy_group_name(g, i) == name) return g;
        }
    }
    return L_NONE;
}

// Whether a group needs loading for `class X` of one of its names (X not
// there): not while it is loading -- its own `module FmrbSpriteLimits` and
// `class SpriteImage` come here then, from its top-level proc on the VM's
// call stack -- and not once it has loaded (another of its names is there:
// only remove_const took X away). Read from the VM as it is rather than
// kept in a record: a hidden ivar of Object (as before) is one more entry
// in Object's table of constants, and an app at a power of two (FlappyDemo:
// 128) paid a doubled table for it (2,560 B on the native build,
// doc/lazy_gem_init/report/l4b.md).
static mrb_bool lazy_group_wanted(mrb_state *mrb, int group)
{
    const struct RProc *top = group == L_SPRITE    ? fmrb_lazy_mrblib_sprite_top
                              : group == L_TILEMAP ? fmrb_lazy_mrblib_tilemap_top
                                                   : fmrb_lazy_mrblib_uitabs_top;
    for (const mrb_callinfo *ci = mrb->c->ci; ci >= mrb->c->cibase; ci--) {
        if (ci->proc == top) return FALSE;
    }
    mrb_value object = mrb_obj_value(mrb->object_class);
    for (int i = 0; i < L_NAMES; i++) {
        if (mrb_const_defined_at(mrb, object, lazy_group_name(group, i))) return FALSE;
    }
    return TRUE;
}

// The lazy gems, as their names are in the build. A gem the build does not
// have (no WiFi, no Asterism) is not found by mrb_gem_init_by_name, and its
// names stay missing.
enum {
    G_ZENOH, G_ASTERISM, G_FMRB_ASTERISM,
    G_MIDI, G_MIDI_MML, G_FMRB_MIDI,
    G_MBEDTLS, G_SOCKET, G_URI, G_NET_HTTP, G_NET_WEBSOCKET,
    G_PICORABBIT, G_JSON, G_FFT, G_RAYCAST, G_SPINEL_HELLO, G_NATIVE_LIB,
    G_RACK, G_RACK_LITE,
    G_REGEXP, G_SYMBOL_EXT, G_CLASS_EXT, G_RANGE_EXT,
    G_ENCODING, G_PACK, G_BASE64, G_DIGEST,
    G_PROC_EXT, G_METHOD, G_TOPLEVEL_EXT, G_ENUM_CHAIN, G_PROC_BINDING, G_STRFTIME,
    G_TASK_THREAD, G_TASK_MONITOR, G_THREAD_IO, G_CRUBY_COMPAT,
#ifdef FMRB_HAS_CAMERA
    G_CAMERA,
#endif
#ifdef FMRB_HAS_STACKCHAN
    G_STACKCHAN,
#endif
    G_COUNT
};

static const char *const lazy_gem_names[G_COUNT] = {
    "picoruby-asterism-zenoh", "picoruby-asterism", "picoruby-fmrb-asterism",
    "picoruby-midi", "picoruby-midi-mml", "picoruby-fmrb-midi",
    "picoruby-mbedtls", "picoruby-socket", "picoruby-uri", "picoruby-net-http", "picoruby-net-websocket",
    "picoruby-fmrb-picorabbit", "picoruby-json", "picoruby-fmrb-fft", "picoruby-fmrb-raycast",
    "picoruby-fmrb-spinel-hello", "picoruby-fmrb-native-lib",
    "picoruby-fmrb-rack", "picoruby-fmrb-rack-lite",
    "mruby-regexp", "mruby-symbol-ext", "mruby-class-ext", "mruby-range-ext",
    "mruby-encoding", "mruby-pack", "picoruby-base64", "picoruby-digest",
    "mruby-proc-ext", "mruby-method", "mruby-toplevel-ext", "mruby-enum-chain", "mruby-proc-binding",
    "mruby-strftime", "mruby-task-thread", "mruby-task-monitor", "picoruby-fmrb-thread-io",
    "picoruby-cruby-compat",
#ifdef FMRB_HAS_CAMERA
    "picoruby-fmrb-camera",
#endif
#ifdef FMRB_HAS_STACKCHAN
    "picoruby-fmrb-stackchan",
#endif
};

// 64 bits: the table has more than 32 gems
typedef uint64_t lazy_mask_t;
#define GEM(g) ((lazy_mask_t)1 << (g))
#define ALL_GEMS (G_COUNT >= 64 ? ~(lazy_mask_t)0 : GEM(G_COUNT) - 1)
#define CRUBY_GEMS (GEM(G_REGEXP) | GEM(G_SYMBOL_EXT) | GEM(G_CLASS_EXT) | GEM(G_RANGE_EXT) | \
                    GEM(G_ENCODING) | GEM(G_PACK) | GEM(G_BASE64) | GEM(G_DIGEST) | GEM(G_PROC_EXT) | \
                    GEM(G_METHOD) | GEM(G_TOPLEVEL_EXT) | GEM(G_ENUM_CHAIN) | GEM(G_PROC_BINDING) | GEM(G_STRFTIME) | \
                    GEM(G_THREAD_IO) | GEM(G_CRUBY_COMPAT))
// CRuby's threads (doc/rack_server N10): set up when an app names Thread,
// Mutex, Queue or Monitor, not with CRubyCompat (N11a), with the gem of the
// waits that let them run (picoruby-fmrb-thread-io, N14; the compat gem
// depends on it). That gem leaves these names to mruby-task-thread and
// mruby-task-monitor where the build has them (Object.__lazy_threads?), and
// defines its one-thread forms elsewhere (the browser build).
#define THREAD_GEMS (GEM(G_TASK_THREAD) | GEM(G_TASK_MONITOR) | GEM(G_THREAD_IO))

// The gems that reopen `module Fmrb`. The first one set up brings the others
// (lazy_gems_init): once Fmrb is there, const_missing does not come here for
// Fmrb::Raycast.
#define FMRB_GEMS (GEM(G_FFT) | GEM(G_RAYCAST) | GEM(G_SPINEL_HELLO))

// The gems a top-level name needs: every gem that defines something under
// it (Asterism is zenoh's C and asterism's mrblib, Net is net-http's and
// net-websocket's, Fmrb is three gems' modules). Each gem brings the lazy
// gems it depends on (asterism brings zenoh, net-http socket and uri).
static lazy_mask_t lazy_gems_of(mrb_state *mrb, mrb_sym name)
{
    switch (name) {
    case MRB_SYM(Asterism):
        return GEM(G_ZENOH) | GEM(G_ASTERISM);
    case MRB_SYM(FmrbAsterism):
        return GEM(G_FMRB_ASTERISM);
    case MRB_SYM(MIDI):
        return GEM(G_MIDI) | GEM(G_MIDI_MML) | GEM(G_FMRB_MIDI);
    case MRB_SYM(FmrbMidi):
        return GEM(G_FMRB_MIDI);
    case MRB_SYM(MbedTLS):
        return GEM(G_MBEDTLS);
    case MRB_SYM(BasicSocket):
    case MRB_SYM(Socket):
    case MRB_SYM(TCPSocket):
    case MRB_SYM(UDPSocket):
    case MRB_SYM(TCPServer):
    case MRB_SYM(SSLSocket):
    case MRB_SYM(SSLContext):
    case MRB_SYM(Addrinfo):
    case MRB_SYM(SocketError):
    case MRB_SYM(EOFError):
        return GEM(G_SOCKET);
    case MRB_SYM(URI):
        return GEM(G_URI);
    case MRB_SYM(Net):
        return GEM(G_NET_HTTP) | GEM(G_NET_WEBSOCKET);
    case MRB_SYM(PicoRabbit):
        return GEM(G_PICORABBIT);
    case MRB_SYM(JSON):
        return GEM(G_JSON);
    case MRB_SYM(Fmrb):
        return FMRB_GEMS;
    case MRB_SYM(FftCore):
    case MRB_SYM(FftCoreQ15):
    case MRB_SYM(FftNative):
        return GEM(G_FFT);
    case MRB_SYM(RaycastCore):
    case MRB_SYM(RaycastNative):
        return GEM(G_RAYCAST);
    case MRB_SYM(SpinelHelloCore):
    case MRB_SYM(SpinelHelloNative):
        return GEM(G_SPINEL_HELLO);
    case MRB_SYM(NativeLib):
        return GEM(G_NATIVE_LIB);
#ifdef FMRB_HAS_CAMERA
    // A board with a camera alone (doc/camera)
    case MRB_SYM(Camera):
        return GEM(G_CAMERA);
#endif
#ifdef FMRB_HAS_STACKCHAN
    // The robot alone (doc/stackchan)
    case MRB_SYM(StackChan):
        return GEM(G_STACKCHAN);
#endif
    // the Web apps (doc/rack_server): the server's name (the gem brings
    // picoruby-socket), and rack's for the small Rack, but not in a VM that
    // runs CRuby's libraries: the real rack (from the SD card or storage, N3) defines
    // the name there
    case MRB_SYM(FmrbRack):
        return GEM(G_RACK);
    case MRB_SYM(Rack):
        if (mrb_const_defined_at(mrb, mrb_obj_value(mrb->object_class), MRB_SYM(CRubyCompat))) return 0;
        return GEM(G_RACK_LITE);
    // Regexp (a literal looks the name up too)
    case MRB_SYM(Regexp):
    case MRB_SYM(MatchData):
        return GEM(G_REGEXP);
    case MRB_SYM(Encoding):
        return GEM(G_ENCODING);
    // CRuby's threads over mruby-task (doc/rack_server N10), and the waits
    // that let them run (picoruby-fmrb-thread-io, N14). Before that gem in
    // the table: its one-thread Mutex, Queue and Monitor are defined only
    // where these names are not there.
    case MRB_SYM(Thread):
    case MRB_SYM(ThreadError):
    case MRB_SYM(Mutex):
    case MRB_SYM(ConditionVariable):
    case MRB_SYM(Queue):
    case MRB_SYM(SizedQueue):
    case MRB_SYM(ClosedQueueError):
        return GEM(G_TASK_THREAD) | GEM(G_THREAD_IO);
    // the gem's own module: not with the threads (the compat gem's VM sets
    // up this gem, and the threads only when the app names them, N11a)
    case MRB_SYM(FmrbThreadIO):
        return GEM(G_THREAD_IO);
    case MRB_SYM(Monitor):
    case MRB_SYM(MonitorMixin):
        return GEM(G_TASK_THREAD) | GEM(G_TASK_MONITOR) | GEM(G_THREAD_IO);
    // what CRuby's libraries need of the VM (doc/rack_server N3): asked for
    // by name before the first file of the board's gems loads
    // (picoruby-fmrb-const). Regexp first: the compat gem reopens it. Not
    // set up by Digest or Base64: the transfer and chat apps ask
    // const_defined?(:Digest) and go on to mbedTLS without it.
    case MRB_SYM(CRubyCompat):
        return CRUBY_GEMS;
#if defined(FMRB_PLATFORM_WASM)
    // The browser build had Digest::SHA256 at boot (picoruby-fmrb-sha256)
    // until picoruby-digest took its place (doc/rack_server N11b): there an
    // app that names Digest still finds it.
    case MRB_SYM(Digest):
        return GEM(G_DIGEST);
#endif
    default:
        return 0;
    }
}

// picoruby-machine's alloc.c (lib/upstream/patch): the trim of the method
// tables mrb_open_with_custom_alloc does after the boot's gems. Weak: a build
// of this gem without that allocator only keeps the tables as they grew.
void mrb_fmrb_trim_method_tables(mrb_state *mrb) __attribute__((weak));

// The socket waits of picoruby-fmrb-thread-io (doc/rack_server N14) go on
// the socket classes when both gems are there, whichever came first: the
// gem puts them on at its own initialization when the socket gem is there
// already, and here when the socket gem (named, or a dependency of another
// gem) is set up after it. FmrbThreadIO.wrap_sockets does each part once.
// The socket gem alone does not set up the thread gem: an app without
// threads keeps the socket's own reads.
static void lazy_thread_io_sockets(mrb_state *mrb)
{
    mrb_value object = mrb_obj_value(mrb->object_class);
    if (!mrb_const_defined_at(mrb, object, MRB_SYM(FmrbThreadIO))) return;
    if (!mrb_const_defined_at(mrb, object, MRB_SYM(TCPSocket))) return;
    mrb_value tio = mrb_const_get(mrb, object, MRB_SYM(FmrbThreadIO));
    // Not while the gem's own mrblib is still on its way to defining it
    if (!mrb_respond_to(mrb, tio, MRB_SYM(wrap_sockets))) return;
    mrb_funcall_id(mrb, tio, MRB_SYM(wrap_sockets), 0);
}

// How many lazy gems the VM has initialized (mrb_gem_init_by_name's record).
static mrb_int lazy_gems_done(mrb_state *mrb)
{
    mrb_value rec = mrb_obj_iv_get(mrb, (struct RObject *)mrb->object_class, mrb_intern_lit(mrb, "__mrbgems_lazy__"));
    return mrb_array_p(rec) ? RARRAY_LEN(rec) : 0;
}

// The module several gems share, which each opens in its mrblib (0: none).
// Asterism is not one: its C gem, which the others depend on, makes it.
static mrb_sym lazy_shared_module(int gem)
{
    switch (gem) {
    case G_FFT:
    case G_RAYCAST:
    case G_SPINEL_HELLO:
        return MRB_SYM(Fmrb);
    case G_NET_HTTP:
    case G_NET_WEBSOCKET:
        return MRB_SYM(Net);
    case G_MIDI:
    case G_MIDI_MML:
    case G_FMRB_MIDI:
        return MRB_SYM(MIDI);
    default:
        return 0;
    }
}

// Initializes one gem; FALSE when the build does not have it. The module it
// shares is made first: the first gem's own `module Fmrb` would otherwise find
// it missing and set up the other gems from inside that gem's mrblib
// (mrb_fmrb_lazy_define), one VM loop on the C stack per gem (about 2.5 KB
// each on the P4), which overflowed the 16 KB stack of an app using Fmrb::Fft.
static mrb_bool lazy_gem_init(mrb_state *mrb, int gem)
{
    mrb_value object = mrb_obj_value(mrb->object_class);
    mrb_sym shared = lazy_shared_module(gem);
    mrb_bool made = shared && !mrb_const_defined_at(mrb, object, shared);
    if (made) mrb_define_module_id(mrb, shared);
    if (mrb_gem_init_by_name(mrb, lazy_gem_names[gem])) return TRUE;
    if (made) mrb_const_remove(mrb, object, shared);
    return FALSE;
}

// Initializes the gems of the mask (each once a VM; raises what a gem's
// initialization raises). FALSE when the build has none of them. A gem
// grows its classes' method tables by doubling, as at boot: they are trimmed
// to their size afterwards, as mrb_open's are.
static mrb_bool lazy_gems_init(mrb_state *mrb, lazy_mask_t gems)
{
    mrb_bool any = FALSE;
    mrb_int before = lazy_gems_done(mrb);
    for (int g = 0; g < G_COUNT; g++) {
        if (gems & GEM(g)) {
            if (lazy_gem_init(mrb, g)) any = TRUE;
        }
    }
    if (lazy_gems_done(mrb) != before) {
        // After the first gem has ended, not from inside it: a gem's own
        // `class FftCore` comes here too, finds the gem recorded and changes
        // nothing.
        for (int g = 0; g < G_COUNT; g++) {
            if ((gems & FMRB_GEMS) && (FMRB_GEMS & ~gems & GEM(g))) lazy_gem_init(mrb, g);
        }
        lazy_thread_io_sockets(mrb);
        if (mrb_fmrb_trim_method_tables) mrb_fmrb_trim_method_tables(mrb);
    }
    return any;
}

// FmrbGfx::Mesh and FmrbGfx::Camera3D (doc/line_batch_3d): C classes of
// this gem (ports/esp32/gfx3d.c) with FmrbGfx's 3D methods, set up when an
// app first names one of them. Weak: a build of the gem without its ports
// (a host tool's mruby) has none.
void fmrb_gfx3d_mrb_define(mrb_state *mrb) __attribute__((weak));

static mrb_bool gfx3d_name(mrb_state *mrb, mrb_value mod, mrb_sym name)
{
    if (!fmrb_gfx3d_mrb_define || (name != MRB_SYM(Mesh) && name != MRB_SYM(Camera3D))) return FALSE;
    mrb_value object = mrb_obj_value(mrb->object_class);
    if (!mrb_const_defined_at(mrb, object, MRB_SYM(FmrbGfx))) return FALSE;
    return mrb_obj_equal(mrb, mod, mrb_const_get(mrb, object, MRB_SYM(FmrbGfx)));
}

static void gfx3d_define(mrb_state *mrb)
{
    int ai = mrb_gc_arena_save(mrb);
    fmrb_gfx3d_mrb_define(mrb);
    if (mrb_fmrb_trim_method_tables) mrb_fmrb_trim_method_tables(mrb);
    mrb_gc_arena_restore(mrb, ai);
}

static mrb_value lazy_const_missing(mrb_state *mrb, mrb_value mod)
{
    mrb_sym name;
    mrb_get_args(mrb, "n", &name);
    if (gfx3d_name(mrb, mod, name)) {
        if (!mrb_const_defined_at(mrb, mod, name)) gfx3d_define(mrb);
        if (mrb_const_defined_at(mrb, mod, name)) return mrb_const_get(mrb, mod, name);
    }
    mrb_value object = mrb_obj_value(mrb->object_class);
    int group = lazy_group_of(name);
    lazy_mask_t gems = group != L_NONE ? 0 : lazy_gems_of(mrb, name);
    if (group != L_NONE || gems) {
        // Set up once: a name it defines is in Object from then on, and only
        // a name gone since (remove_const) comes here again.
        if (!mrb_const_defined_at(mrb, object, name)) {
            // The loading runs over this frame's registers (keep_call):
            // the receiver is held for the NameError below
            mrb_gc_protect(mrb, mod);
            int ai = mrb_gc_arena_save(mrb);
            if (group != L_NONE) {
                lazy_loaders[group](mrb);
            } else {
                lazy_gems_init(mrb, gems);
            }
            mrb_gc_arena_restore(mrb, ai);
        }
        if (mrb_const_defined_at(mrb, object, name)) {
            return mrb_const_get(mrb, object, name);
        }
    }
    // As Module#const_missing: the error names the constant, not this frame.
    mrb->c->ci->mid = 0;
    return mrb_const_missing(mrb, mod, name);
}

// The first name of a const_defined? argument (a Symbol, or a String path
// "A::B", "::A::B"), when it is a lazy gem's: the gems it needs, else 0.
static lazy_mask_t lazy_gems_of_path(mrb_state *mrb, mrb_value path)
{
    if (mrb_symbol_p(path)) return lazy_gems_of(mrb, mrb_symbol(path));
    if (!mrb_string_p(path)) return 0;
    const char *p = RSTRING_PTR(path);
    mrb_int len = RSTRING_LEN(path);
    if (len >= 2 && p[0] == ':' && p[1] == ':') {
        p += 2;
        len -= 2;
    }
    mrb_int n = 0;
    while (n < len && p[n] != ':') n++;
    // A name no symbol has yet is no name of the table
    mrb_sym sym = mrb_intern_check(mrb, p, n);
    return sym ? lazy_gems_of(mrb, sym) : 0;
}

// A gem's initialization runs its mrblib on the frame of the C method that
// asked for it (mrb_load_proc), over that frame's registers: the receiver
// and the arguments there are neither readable afterwards nor kept from the
// GC meanwhile. A method that needs them after the initialization takes them
// out first, into an Array the GC arena holds: [receiver, block, args...].
static mrb_value keep_call(mrb_state *mrb, mrb_value self, mrb_value blk, mrb_int argc, const mrb_value *argv)
{
    mrb_value keep = mrb_ary_new_capa(mrb, argc + 2);
    mrb_ary_push(mrb, keep, self);
    mrb_ary_push(mrb, keep, blk);
    for (mrb_int i = 0; i < argc; i++) mrb_ary_push(mrb, keep, argv[i]);
    return keep;
}

#define KEPT_ARGC(keep) (RARRAY_LEN(keep) - 2)
#define KEPT_ARGV(keep) (RARRAY_PTR(keep) + 2)

// Module#const_defined?: mruby's (kept as __const_defined_at_boot?), and
// when it says false of a lazy gem's name that would be looked up in
// Object, the gems are set up and it is asked again.
static mrb_value lazy_const_defined(mrb_state *mrb, mrb_value mod)
{
    const mrb_value *argv;
    mrb_int argc;
    mrb_get_args(mrb, "*", &argv, &argc);
    mrb_sym orig = MRB_SYM_Q(__const_defined_at_boot);
    mrb_value r = mrb_funcall_argv(mrb, mod, orig, argc, argv);
    if (mrb_test(r) || argc < 1) return r;
    mrb_bool inherit = argc < 2 || mrb_test(argv[1]);
    if (!inherit && mrb_obj_ptr(mod) != (struct RObject *)mrb->object_class) return r;
    lazy_mask_t gems = lazy_gems_of_path(mrb, argv[0]);
    if (!gems) return r;
    mrb_value keep = keep_call(mrb, mod, mrb_nil_value(), argc, argv);
    int ai = mrb_gc_arena_save(mrb);
    mrb_bool any = lazy_gems_init(mrb, gems);
    mrb_gc_arena_restore(mrb, ai);
    if (!any) return r;
    return mrb_funcall_argv(mrb, RARRAY_PTR(keep)[0], orig, KEPT_ARGC(keep), KEPT_ARGV(keep));
}

// Kernel#to_json until picoruby-json is initialized (see the top).
static mrb_value lazy_to_json(mrb_state *mrb, mrb_value self)
{
    const mrb_value *argv;
    mrb_int argc;
    mrb_value blk;
    mrb_get_args(mrb, "*&", &argv, &argc, &blk);
    mrb_value keep = keep_call(mrb, self, blk, argc, argv);
    lazy_gems_init(mrb, GEM(G_JSON));
    self = RARRAY_PTR(keep)[0];
    blk = RARRAY_PTR(keep)[1];
    // The gem's to_json comes first now; this one again would loop
    struct RClass *c = mrb_class(mrb, self);
    mrb_method_t m = mrb_method_search_vm(mrb, &c, MRB_SYM(to_json));
    if (MRB_METHOD_UNDEF_P(m) || (MRB_METHOD_CFUNC_P(m) && MRB_METHOD_CFUNC(m) == lazy_to_json)) {
        mrb_raisef(mrb, E_NOMETHOD_ERROR, "undefined method 'to_json' for %T", self);
    }
    return mrb_funcall_with_block(mrb, self, MRB_SYM(to_json), KEPT_ARGC(keep), KEPT_ARGV(keep), blk);
}

// mruby-pack's initialization, from the build's gem table (as the thread
// gem's below). Weak: a build without the gem leaves it NULL.
void GENERATED_TMP_mrb_mruby_pack_gem_init(mrb_state *mrb) __attribute__((weak));

// Array#pack, String#unpack and String#unpack1 until mruby-pack is
// initialized. The gem is lazy since doc/rack_server N3 and was set up with
// the compat gem only, but every VM had these methods before (mruby-pack came
// eagerly with net-websocket, and the browser build named it): an app that
// calls them, and every VM restored from a checkpoint, would get
// NoMethodError. They are methods, not names, so const_missing cannot set the
// gem up: these do, and the gem's own definitions replace them in the same
// classes.
static mrb_value lazy_pack_call(mrb_state *mrb, mrb_value self)
{
    mrb_sym mid = mrb_get_mid(mrb);
    const mrb_value *argv;
    mrb_int argc;
    mrb_value blk;
    mrb_get_args(mrb, "*&", &argv, &argc, &blk);
    mrb_value keep = keep_call(mrb, self, blk, argc, argv);
    lazy_gems_init(mrb, GEM(G_PACK));
    self = RARRAY_PTR(keep)[0];
    blk = RARRAY_PTR(keep)[1];
    // The gem's method comes first now; this one again would loop
    struct RClass *c = mrb_class(mrb, self);
    mrb_method_t m = mrb_method_search_vm(mrb, &c, mid);
    if (MRB_METHOD_UNDEF_P(m) || (MRB_METHOD_CFUNC_P(m) && MRB_METHOD_CFUNC(m) == lazy_pack_call)) {
        mrb_raisef(mrb, E_NOMETHOD_ERROR, "undefined method '%n' for %T", mid, self);
    }
    return mrb_funcall_with_block(mrb, self, mid, KEPT_ARGC(keep), KEPT_ARGV(keep), blk);
}

static void lazy_pack_stub(mrb_state *mrb)
{
    if (!GENERATED_TMP_mrb_mruby_pack_gem_init) return;
    // Not where the gem is set up already
    if (mrb_obj_respond_to(mrb, mrb->array_class, MRB_SYM(pack))) return;
    mrb_define_method_id(mrb, mrb->array_class, MRB_SYM(pack), lazy_pack_call, MRB_ARGS_ANY());
    mrb_define_method_id(mrb, mrb->string_class, MRB_SYM(unpack), lazy_pack_call, MRB_ARGS_ANY());
    mrb_define_method_id(mrb, mrb->string_class, MRB_SYM(unpack1), lazy_pack_call, MRB_ARGS_ANY());
}

// What `class X` / `module X` in Object asks before it makes a new X
// (lib/upstream/patch/mruby/mruby-lazy-define.patch): an app that reopens a
// lazy name before its first use (transfer.rb's `module Asterism`, an app's
// `class SpriteImage`) gets the gem's X, as before the names were lazy, not
// a new, empty X that hides it. The setting up runs in a C function called
// as a block: from the VM's own frame (the `class` instruction), a gem's
// initialization would run over that frame's registers (keep_call), and a
// call puts it above them. A name that stays missing (the build has no such
// gem) is left to the definition, as before.
static mrb_value lazy_define_body(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_sym name;
    mrb_get_args(mrb, "n", &name);
    if (mrb_const_defined_at(mrb, mrb_obj_value(mrb->object_class), name)) return mrb_nil_value();
    int group = lazy_group_of(name);
    if (group != L_NONE) {
        if (lazy_group_wanted(mrb, group)) lazy_loaders[group](mrb);
    } else {
        // A gem's own definitions come here while it initializes: it is
        // recorded by then, and mrb_gem_init_by_name does nothing
        lazy_gems_init(mrb, lazy_gems_of(mrb, name));
    }
    return mrb_nil_value();
}

void mrb_fmrb_lazy_define(mrb_state *mrb, mrb_sym name)
{
    if (lazy_group_of(name) == L_NONE && !lazy_gems_of(mrb, name)) return;
    int ai = mrb_gc_arena_save(mrb);
    struct RProc *body = mrb_proc_new_cfunc(mrb, lazy_define_body);
    mrb_value arg = mrb_symbol_value(name);
    mrb_yield_with_class(mrb, mrb_obj_value(body), 1, &arg, mrb_obj_value(mrb->object_class), mrb->object_class);
    mrb_gc_arena_restore(mrb, ai);
}

static mrb_value init_all_body(mrb_state *mrb, void *ud)
{
    (void)ud;
    /* Not the Rack layers: a Web app (doc/rack_server) holds a listening
       socket, so it is not an app that moves, and the layer is large; the
       baseline of every VM set up for checkpoints would carry it. Nor what
       CRuby's libraries need (Regexp and the compat gem, N3): large, and
       for the Web apps too. */
    lazy_gems_init(mrb, ALL_GEMS & ~(GEM(G_RACK) | GEM(G_RACK_LITE) | CRUBY_GEMS | THREAD_GEMS));
    // and the 3D classes (small): an app may name them after it moved
    if (fmrb_gfx3d_mrb_define) gfx3d_define(mrb);
    return mrb_nil_value();
}

// Every lazy gem of the build but the Rack layer and the CRuby parts, now: for a VM set up for
// checkpoints, whose
// baseline (and the build's checkpoint table, made the same way) has to hold
// what any app may use (main/app/fmrb_app_checkpoint.c). An error is left in
// mrb->exc, as mrb_open() leaves one of a gem's initialization.
void fmrb_lazy_gems_init_all(mrb_state *mrb)
{
    mrb_bool error = FALSE;
    mrb_value r = mrb_protect_error(mrb, init_all_body, NULL, &error);
    if (error) mrb->exc = mrb_obj_ptr(r);
}

// mruby-task-thread's initialization, from the build's gem table
// (mrbgems/gem_init.c): there when the build has the gem, lazy or not.
// Weak: a build without it (Retro, the browser build) leaves it NULL.
void GENERATED_TMP_mrb_mruby_task_thread_gem_init(mrb_state *mrb) __attribute__((weak));

// Object.__lazy_threads?: whether the build has CRuby's threads, so that the
// thread gem (picoruby-fmrb-thread-io, 10_thread.rb) leaves Thread, Mutex,
// Queue and Monitor to them instead of defining its one-thread forms. Answers
// without setting them up.
static mrb_value lazy_threads_p(mrb_state *mrb, mrb_value self)
{
    (void)mrb;
    (void)self;
    return mrb_bool_value(GENERATED_TMP_mrb_mruby_task_thread_gem_init != NULL);
}

// Thread is there from boot (mruby-kernel-ext makes it, the namespace of
// Thread::Backtrace; N10 counted on const_missing and only the compat gem
// set the threads up), so naming it does not reach const_missing: until the
// thread gem is set up, Thread.new and every other class method it lacks
// set it up here. Thread.new would otherwise be Class#new on the empty class.
// Once the gem is there these two come off Thread again (only while they are
// still these: the gem's own definitions are kept) and the call goes on to
// the gem's method.
static mrb_value lazy_thread_new(mrb_state *mrb, mrb_value self);
static mrb_value lazy_thread_missing(mrb_state *mrb, mrb_value self);

static void lazy_thread_unstub(mrb_state *mrb)
{
    mrb_value object = mrb_obj_value(mrb->object_class);
    if (!mrb_const_defined_at(mrb, object, MRB_SYM(Thread))) return;
    mrb_value th = mrb_const_get(mrb, object, MRB_SYM(Thread));
    if (!mrb_class_p(th)) return;
    struct RClass *sc = mrb_class(mrb, th);
    const mrb_sym names[] = {MRB_SYM(new), MRB_SYM(method_missing)};
    const mrb_func_t funcs[] = {lazy_thread_new, lazy_thread_missing};
    for (int i = 0; i < 2; i++) {
        struct RClass *c = sc;
        mrb_method_t m = mrb_method_search_vm(mrb, &c, names[i]);
        if (c == sc && !MRB_METHOD_UNDEF_P(m) && MRB_METHOD_CFUNC_P(m) && MRB_METHOD_CFUNC(m) == funcs[i]) {
            mrb_remove_method(mrb, sc, names[i]);
        }
    }
}

static mrb_value lazy_thread_new(mrb_state *mrb, mrb_value self)
{
    const mrb_value *argv;
    mrb_int argc;
    mrb_value blk;
    mrb_get_args(mrb, "*&", &argv, &argc, &blk);
    mrb_value keep = keep_call(mrb, self, blk, argc, argv);
    lazy_gems_init(mrb, GEM(G_TASK_THREAD) | GEM(G_THREAD_IO));
    lazy_thread_unstub(mrb);
    return mrb_funcall_with_block(mrb, RARRAY_PTR(keep)[0], MRB_SYM(new), KEPT_ARGC(keep), KEPT_ARGV(keep),
                                  RARRAY_PTR(keep)[1]);
}

static mrb_value lazy_thread_missing(mrb_state *mrb, mrb_value self)
{
    mrb_sym name;
    const mrb_value *argv;
    mrb_int argc;
    mrb_value blk;
    mrb_get_args(mrb, "n*&", &name, &argv, &argc, &blk);
    mrb_value keep = keep_call(mrb, self, blk, argc, argv);
    lazy_gems_init(mrb, GEM(G_TASK_THREAD) | GEM(G_THREAD_IO));
    lazy_thread_unstub(mrb);
    // A name the gem does not have either ends in Object's method_missing
    // now (NoMethodError), as it would have without this.
    return mrb_funcall_with_block(mrb, RARRAY_PTR(keep)[0], name, KEPT_ARGC(keep), KEPT_ARGV(keep),
                                  RARRAY_PTR(keep)[1]);
}

static void lazy_thread_stub(mrb_state *mrb)
{
    if (!GENERATED_TMP_mrb_mruby_task_thread_gem_init) return;
    // This gem may be set up before mruby-kernel-ext: the class is made here
    // then, and kernel-ext's mrb_define_class_id takes the same one.
    struct RClass *c = mrb_define_class_id(mrb, MRB_SYM(Thread), mrb->object_class);
    // Not where the gem is there already (set up at boot)
    if (mrb_respond_to(mrb, mrb_obj_value(c), MRB_SYM(current))) return;
    mrb_define_class_method_id(mrb, c, MRB_SYM(new), lazy_thread_new, MRB_ARGS_ANY());
    mrb_define_class_method_id(mrb, c, MRB_SYM(method_missing), lazy_thread_missing, MRB_ARGS_ANY());
}

void fmrb_lazy_mrblib_init(mrb_state *mrb)
{
    mrb_define_class_method_id(mrb, mrb->object_class, MRB_SYM_Q(__lazy_threads), lazy_threads_p, MRB_ARGS_NONE());
    lazy_thread_stub(mrb);
    lazy_pack_stub(mrb);
    struct RClass *module = mrb->module_class;
    mrb_define_method_id(mrb, module, MRB_SYM(const_missing), lazy_const_missing, MRB_ARGS_REQ(1));
    mrb_alias_method(mrb, module, MRB_SYM_Q(__const_defined_at_boot), MRB_SYM_Q(const_defined));
    mrb_define_method_id(mrb, module, MRB_SYM_Q(const_defined), lazy_const_defined, MRB_ARGS_ARG(1, 1));
    // Only while JSON is lazy: an eager one has included its module by now
    if (!mrb_const_defined_at(mrb, mrb_obj_value(mrb->object_class), MRB_SYM(JSON))) {
        mrb_define_method_id(mrb, mrb->kernel_module, MRB_SYM(to_json), lazy_to_json, MRB_ARGS_ANY());
    }
}
