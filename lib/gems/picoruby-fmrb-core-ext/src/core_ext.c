/*
 * Core methods that the editor's type list (sig/) promises and the app VM did
 * not have (doc/ai_app_dev D2c). Each behaves as in CRuby for the forms the
 * signature lists; see the comment above each function for what else it takes.
 *
 * Every class and Kernel gets a read-only method table (MRB_MT_INIT_ROM: one
 * small layer per class and VM) rather than entries in its ordinary table,
 * which would grow that table to twice its size when it is full.
 */
#include <mruby.h>
#include <mruby/array.h>
#include <mruby/class.h>
#include <mruby/hash.h>
#include <mruby/presym.h>
#include <mruby/proc.h>
#include <mruby/string.h>
#include <mruby/variable.h>

/* Array#count -> Integer
 * Array#count(obj) -> the elements == obj
 * Array#count { |e| ... } -> the elements the block is true for */
static mrb_value
ary_count(mrb_state *mrb, mrb_value self)
{
  mrb_value obj, blk;
  mrb_int argc = mrb_get_args(mrb, "|o&", &obj, &blk);
  if (argc == 0 && mrb_nil_p(blk)) {
    return mrb_int_value(mrb, RARRAY_LEN(self));
  }
  mrb_int n = 0;
  /* The length is read every time: the block may change the array. */
  for (mrb_int i = 0; i < RARRAY_LEN(self); i++) {
    mrb_value e = RARRAY_PTR(self)[i];
    if (argc > 0) {
      if (mrb_equal(mrb, e, obj)) n++;
    }
    else if (mrb_test(mrb_yield(mrb, blk, e))) {
      n++;
    }
  }
  return mrb_int_value(mrb, n);
}

struct key_search {
  mrb_value target;
  mrb_value key;
  mrb_bool found;
};

static int
hash_key_i(mrb_state *mrb, mrb_value key, mrb_value val, void *data)
{
  struct key_search *s = (struct key_search *)data;
  if (mrb_equal(mrb, val, s->target)) {
    s->key = key;
    s->found = TRUE;
    return 1;
  }
  return 0;
}

/* Hash#key(value) -> the first key whose value == value, or nil */
static mrb_value
hash_key(mrb_state *mrb, mrb_value self)
{
  struct key_search s;
  mrb_get_args(mrb, "o", &s.target);
  s.key = mrb_nil_value();
  s.found = FALSE;
  mrb_hash_foreach(mrb, mrb_hash_ptr(self), hash_key_i, &s);
  return s.found ? s.key : mrb_nil_value();
}

/* Hash#merge!(other, ...) -> self
 * With a block, a key both have gets block(key, old, new). */
static mrb_value
hash_merge_bang(mrb_state *mrb, mrb_value self)
{
  const mrb_value *argv;
  mrb_int argc;
  mrb_value blk;
  mrb_get_args(mrb, "*&", &argv, &argc, &blk);
  for (mrb_int i = 0; i < argc; i++) {
    mrb_value other = argv[i];
    mrb_ensure_hash_type(mrb, other);
    if (mrb_nil_p(blk)) {
      mrb_hash_merge(mrb, self, other);
      continue;
    }
    /* The keys first: the block may change either hash. */
    mrb_value keys = mrb_hash_keys(mrb, other);
    int ai = mrb_gc_arena_save(mrb);
    for (mrb_int k = 0; k < RARRAY_LEN(keys); k++) {
      mrb_value key = RARRAY_PTR(keys)[k];
      mrb_value val = mrb_hash_get(mrb, other, key);
      if (mrb_hash_key_p(mrb, self, key)) {
        mrb_value args[3] = { key, mrb_hash_get(mrb, self, key), val };
        val = mrb_yield_argv(mrb, blk, 3, args);
      }
      mrb_hash_set(mrb, self, key, val);
      mrb_gc_arena_restore(mrb, ai);
    }
  }
  return self;
}

/* Hash#to_h -> self */
static mrb_value
hash_to_h(mrb_state *mrb, mrb_value self)
{
  return self;
}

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

static mrb_value
nil_to_i(mrb_state *mrb, mrb_value self)
{
  return mrb_fixnum_value(0);
}

#ifndef MRB_NO_FLOAT
static mrb_value
nil_to_f(mrb_state *mrb, mrb_value self)
{
  return mrb_float_value(mrb, 0.0);
}
#endif

static mrb_value
nil_to_h(mrb_state *mrb, mrb_value self)
{
  return mrb_hash_new(mrb);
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

static const mrb_mt_entry ary_rom_entries[] = {
  MRB_MT_ENTRY(ary_count, MRB_SYM(count), MRB_ARGS_OPT(1) | MRB_ARGS_BLOCK()),
};

static const mrb_mt_entry hash_rom_entries[] = {
  MRB_MT_ENTRY(hash_key,        MRB_SYM(key),    MRB_ARGS_REQ(1)),
  MRB_MT_ENTRY(hash_merge_bang, MRB_SYM_B(merge), MRB_ARGS_ANY() | MRB_ARGS_BLOCK()),
  MRB_MT_ENTRY(hash_to_h,       MRB_SYM(to_h),   MRB_ARGS_NONE()),
};

static const mrb_mt_entry int_rom_entries[] = {
  MRB_MT_ENTRY(int_bit, MRB_OPSYM(aref), MRB_ARGS_REQ(1)),
};

static const mrb_mt_entry nil_rom_entries[] = {
  MRB_MT_ENTRY(nil_to_i, MRB_SYM(to_i), MRB_ARGS_NONE()),
#ifndef MRB_NO_FLOAT
  MRB_MT_ENTRY(nil_to_f, MRB_SYM(to_f), MRB_ARGS_NONE()),
#endif
  MRB_MT_ENTRY(nil_to_h, MRB_SYM(to_h), MRB_ARGS_NONE()),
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
  MRB_MT_INIT_ROM(mrb, mrb->array_class, ary_rom_entries);
  MRB_MT_INIT_ROM(mrb, mrb->hash_class, hash_rom_entries);
  MRB_MT_INIT_ROM(mrb, mrb->integer_class, int_rom_entries);
  MRB_MT_INIT_ROM(mrb, mrb->nil_class, nil_rom_entries);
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
