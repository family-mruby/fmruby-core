/*
 * Core methods that the editor's type list (sig/) promises and the app VM did
 * not have (doc/ai_app_dev D2c). Each behaves as in CRuby for the forms the
 * signature lists; see the comment above each function for what else it takes.
 * Array#count, Hash#key, #merge!, #to_h and nil.to_i, to_f, to_h were here
 * too; mruby-enum-ext, -hash-ext and -object-ext have them now
 * (doc/picoruby_sync/report/y5b.md).
 *
 * Every class and Kernel gets a read-only method table (MRB_MT_INIT_ROM: one
 * small layer per class and VM) rather than entries in its ordinary table,
 * which would grow that table to twice its size when it is full.
 */
#include <mruby.h>
#include <mruby/class.h>
#include <mruby/presym.h>
#include <mruby/proc.h>
#include <mruby/string.h>
#include <mruby/variable.h>

/* Integer#[](n) -> the bit at n, 0 or 1 (a negative n gives 0; past the
 * width, the sign) */
static mrb_value
int_bit(mrb_state *mrb, mrb_value self)
{
  mrb_int n;
  mrb_get_args(mrb, "i", &n);
  mrb_int v = mrb_integer(self);
  if (n < 0) return mrb_fixnum_value(0);
  if (n >= (mrb_int)(sizeof(mrb_int) * 8)) return mrb_fixnum_value(v < 0 ? 1 : 0);
  return mrb_fixnum_value((v >> n) & 1);
}

/* Module#name -> "Foo::Bar", or nil for an anonymous class */
static mrb_value
mod_name(mrb_state *mrb, mrb_value self)
{
  mrb_value name = mrb_class_path(mrb, mrb_class_ptr(self));
  if (mrb_string_p(name)) {
    mrb_basic_ptr(name)->frozen = 1;
  }
  return name;
}

/* Kernel#proc { ... } -> the block as a Proc */
static mrb_value
kernel_proc(mrb_state *mrb, mrb_value self)
{
  mrb_value blk;
  mrb_get_args(mrb, "&!", &blk);
  return blk;
}

/* Kernel#relinquish -> true. Task.pass under its mruby/c name: from a Task
 * it lets the other Tasks run, from the app's main code it runs one ready
 * Task. Task.pass's own function is called in this method's frame, which is
 * a frame like its own (it raises when a C function is between it and the
 * Task, as Task.pass does). */
static mrb_value
kernel_relinquish(mrb_state *mrb, mrb_value self)
{
  if (mrb_class_defined_id(mrb, MRB_SYM(Task))) {
    struct RClass *task = mrb_class_get_id(mrb, MRB_SYM(Task));
    struct RClass *meta = mrb_class_ptr(mrb_singleton_class(mrb, mrb_obj_value(task)));
    mrb_method_t m = mrb_method_search_vm(mrb, &meta, MRB_SYM(pass));
    if (!MRB_METHOD_UNDEF_P(m) && MRB_METHOD_CFUNC_P(m)) {
      MRB_METHOD_CFUNC(m)(mrb, mrb_obj_value(task));
    }
  }
  return mrb_true_value();
}

static const mrb_mt_entry int_rom_entries[] = {
  MRB_MT_ENTRY(int_bit, MRB_OPSYM(aref), MRB_ARGS_REQ(1)),
};

static const mrb_mt_entry mod_rom_entries[] = {
  MRB_MT_ENTRY(mod_name, MRB_SYM(name), MRB_ARGS_NONE()),
};

static const mrb_mt_entry kernel_rom_entries[] = {
  MRB_MT_ENTRY(kernel_proc,       MRB_SYM(proc),       MRB_ARGS_BLOCK()),
  MRB_MT_ENTRY(kernel_relinquish, MRB_SYM(relinquish), MRB_ARGS_NONE()),
};

void
mrb_picoruby_fmrb_core_ext_gem_init(mrb_state *mrb)
{
  MRB_MT_INIT_ROM(mrb, mrb->integer_class, int_rom_entries);
  MRB_MT_INIT_ROM(mrb, mrb->module_class, mod_rom_entries);
  /* Kernel's table is shared by pointer with the include in Object: a ROM
   * layer goes behind a mutable top (which keeps the pointer), never on top
   * of a read-only one (which would move it). Two entries put into the
   * mutable table instead would grow it to twice its size (about 450 more
   * bytes a VM on the sim, measured). */
  struct RClass *k = mrb->kernel_module;
  if (k->mt && !(k->mt->alloc & MRB_MT_READONLY_BIT)) {
    MRB_MT_INIT_ROM(mrb, k, kernel_rom_entries);
  }
  else {
    mrb_define_method_id(mrb, k, MRB_SYM(proc), kernel_proc, MRB_ARGS_BLOCK());
    mrb_define_method_id(mrb, k, MRB_SYM(relinquish), kernel_relinquish, MRB_ARGS_NONE());
  }
}

void
mrb_picoruby_fmrb_core_ext_gem_final(mrb_state *mrb)
{
}
