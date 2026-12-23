/* As an mrbgem the binding does nothing by itself: the program attaches. */
#include <mruby.h>

void mrb_mruby_pico_aot_gem_init(mrb_state *mrb);
void mrb_mruby_pico_aot_gem_final(mrb_state *mrb);

void mrb_mruby_pico_aot_gem_init(mrb_state *mrb) { (void)mrb; }
void mrb_mruby_pico_aot_gem_final(mrb_state *mrb) { (void)mrb; }
