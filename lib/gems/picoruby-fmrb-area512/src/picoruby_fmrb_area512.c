/*
 * The gem's entry point, as the mrbgem system wants it.
 *
 * The binding is in ports/esp32/ (compiled by the picoruby-esp32 component,
 * the native and the browser builds: it needs main/'s headers), the same
 * split the other fmrb gems use. See ports/esp32/a512.h for what the gem is.
 *
 * Parts of the gem are written from the C of AREA512
 * (https://github.com/engneer-hamachan/area512, MIT License,
 * Copyright (c) 2026 hamachang); see the LICENSE file of this gem.
 */
#include "picoruby.h"

/* ports/esp32/a512_core.c */
extern void mrb_fmrb_area512_init(mrb_state *mrb);
extern void mrb_fmrb_area512_final(mrb_state *mrb);

void
mrb_picoruby_fmrb_area512_gem_init(mrb_state *mrb)
{
  mrb_fmrb_area512_init(mrb);
}

void
mrb_picoruby_fmrb_area512_gem_final(mrb_state *mrb)
{
  mrb_fmrb_area512_final(mrb);
}
