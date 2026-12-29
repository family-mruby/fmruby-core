/*
 * The gem's entry point, as the mrbgem system wants it. The module is in
 * ports/esp32/stackchan.c, which the picoruby-esp32 component compiles (it
 * needs the firmware's headers), the same split as the other fmrb gems.
 */
#include "picoruby.h"

extern void mrb_fmrb_stackchan_init(mrb_state *mrb);

void
mrb_picoruby_fmrb_stackchan_gem_init(mrb_state *mrb)
{
  mrb_fmrb_stackchan_init(mrb);
}

void
mrb_picoruby_fmrb_stackchan_gem_final(mrb_state *mrb)
{
  (void)mrb;
}
