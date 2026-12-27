/*
 * The gem's entry point, as the mrbgem system wants it. The class is in
 * ports/esp32/camera.c, which the picoruby-esp32 component compiles (it needs
 * the firmware's headers), the same split as the other fmrb gems.
 */
#include "picoruby.h"

extern void mrb_fmrb_camera_init(mrb_state *mrb);

void
mrb_picoruby_fmrb_camera_gem_init(mrb_state *mrb)
{
  mrb_fmrb_camera_init(mrb);
}

void
mrb_picoruby_fmrb_camera_gem_final(mrb_state *mrb)
{
  (void)mrb;
}
