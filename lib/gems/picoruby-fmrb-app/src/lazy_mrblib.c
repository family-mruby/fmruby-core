// The mrblib groups a VM loads when it first names one of their constants
// (mrbgem.rake's lazy_groups): the sprites and the tile maps. Module#const_missing
// is where a name that is not there arrives from any scope (a constant in a
// method, Foo::TileMap, Object.const_get), so it loads the group of a name of
// ours and answers the constant; any other name goes on to mruby's NameError.
//
// What an app sees: the constants work as before from the first use on.
// Before it, defined?(TileMap) is nil and Object.const_defined?(:TileMap)
// false (no app asks).

#include <mruby.h>
#include <mruby/class.h>
#include <mruby/variable.h>
#include <mruby/presym.h>
#include <mruby/internal.h>

void fmrb_lazy_mrblib_sprite(mrb_state *mrb);
void fmrb_lazy_mrblib_tilemap(mrb_state *mrb);
void fmrb_lazy_mrblib_init(mrb_state *mrb);

typedef void (*lazy_loader_t)(mrb_state *mrb);

static lazy_loader_t lazy_loader(mrb_sym name)
{
    switch (name) {
    case MRB_SYM(FmrbSpriteLimits):
    case MRB_SYM(SpriteImage):
    case MRB_SYM(SpriteInstance):
        return fmrb_lazy_mrblib_sprite;
    case MRB_SYM(TileSheet):
    case MRB_SYM(TileMap):
    case MRB_SYM(TileRing):
        return fmrb_lazy_mrblib_tilemap;
    default:
        return NULL;
    }
}

static mrb_value lazy_const_missing(mrb_state *mrb, mrb_value mod)
{
    mrb_sym name;
    mrb_get_args(mrb, "n", &name);
    lazy_loader_t load = lazy_loader(name);
    if (load) {
        mrb_value object = mrb_obj_value(mrb->object_class);
        // Loaded once: a name the group defines is in Object from then on,
        // and only a name gone since (remove_const) comes here again.
        if (!mrb_const_defined_at(mrb, object, name)) {
            int ai = mrb_gc_arena_save(mrb);
            load(mrb);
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

void fmrb_lazy_mrblib_init(mrb_state *mrb)
{
    mrb_define_method_id(mrb, mrb->module_class, MRB_SYM(const_missing), lazy_const_missing,
                         MRB_ARGS_REQ(1));
}
