#include "mruby.h"

/*
 * The mruby VM takes Random from mruby-random and Random.urandom from
 * mruby-random-urandom. On a board, Random.urandom reads the HAL below.
 * A POSIX build takes the posix port of mruby-random-urandom instead, so
 * this file gives no second definition there.
 */
#include "urandom_hal.h"

#if !defined(PICORB_PLATFORM_POSIX)

int
mrb_hal_urandom(mrb_state *mrb, void *buf, size_t len)
{
  (void)mrb;
  return picorb_random_bytes(buf, len);
}

#endif

/*
 * family-mruby: seed the default Random (Kernel#rand, Array#shuffle ...)
 * from the platform's random bytes. mruby-random seeds it with time(NULL)
 * and an address, and a board whose clock is not set counts seconds from
 * boot: an app started at the same moment of every boot, in the same place
 * of the VM pool, would draw the same numbers each time. The bytes are
 * esp_random()'s on a board and /dev/urandom's on a POSIX build (the
 * browser's crypto.getRandomValues).
 */
void
mrb_picoruby_random_gem_init(mrb_state *mrb)
{
  uint32_t seed;
  if (mrb_hal_urandom(mrb, &seed, sizeof(seed)) == 0) {
    mrb_funcall(mrb, mrb_obj_value(mrb_class_get(mrb, "Random")), "srand", 1,
                mrb_int_value(mrb, (mrb_int)seed));
  }
}

void
mrb_picoruby_random_gem_final(mrb_state *mrb)
{
  (void)mrb;
}
