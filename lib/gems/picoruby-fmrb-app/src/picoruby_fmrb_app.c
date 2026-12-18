#include "picoruby.h"
#include "../include/picoruby_fmrb_app.h"

void fmrb_lazy_mrblib_init(mrb_state *mrb);

// Gem initialization functions required by mrbgem system
void
mrb_picoruby_fmrb_app_gem_init(mrb_state *mrb)
{
  mrb_picoruby_fmrb_app_init_impl(mrb);
  fmrb_lazy_mrblib_init(mrb);
}

void
mrb_picoruby_fmrb_app_gem_final(mrb_state *mrb)
{
  mrb_picoruby_fmrb_app_final_impl(mrb);
}
