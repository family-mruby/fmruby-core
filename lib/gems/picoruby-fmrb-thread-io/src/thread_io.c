/*
 * picoruby-fmrb-thread-io: the C half (Process.clock_gettime's clock, which
 * the waits of this gem measure their limits with).
 */
#include <time.h>
#include <mruby.h>

/* Process.__clock(id) -> Float seconds of the POSIX clock id */
static mrb_value
thread_io_clock(mrb_state *mrb, mrb_value self)
{
  mrb_int id;
  mrb_get_args(mrb, "i", &id);
  struct timespec ts;
  clockid_t c = CLOCK_REALTIME;
  if (id == 1) c = CLOCK_MONOTONIC;
#ifdef CLOCK_PROCESS_CPUTIME_ID
  else if (id == 2) c = CLOCK_PROCESS_CPUTIME_ID;
#endif
  if (clock_gettime(c, &ts) != 0) {
    mrb_raise(mrb, E_ARGUMENT_ERROR, "clock_gettime failed");
  }
  return mrb_float_value(mrb, (mrb_float)ts.tv_sec + (mrb_float)ts.tv_nsec / 1e9);
}

void
mrb_picoruby_fmrb_thread_io_gem_init(mrb_state *mrb)
{
  struct RClass *process = mrb_define_module(mrb, "Process");
  mrb_define_module_function(mrb, process, "__clock", thread_io_clock, MRB_ARGS_REQ(1));
}

void
mrb_picoruby_fmrb_thread_io_gem_final(mrb_state *mrb)
{
}
