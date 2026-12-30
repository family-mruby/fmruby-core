/*
 * long_sleep.c - between mrblib/long_sleep.rb and the firmware's table of who
 * sleeps (edge/backend/long_sleep_edge.c).
 */
#include <mruby.h>
#include <mruby/class.h>
#include <mruby/numeric.h>

#include "task.h"

/* The firmware's: the time of day in ms; `task` sleeps until then, and is
 * awake again. */
double fmrb_edge_sleep_now(void);
void fmrb_edge_sleep_begin(mrb_state *mrb, const void *task, double until_ms);
void fmrb_edge_sleep_end(mrb_state *mrb, const void *task);

#if defined(FMRB_PLATFORM_NATIVE) || defined(ESP32_PLATFORM)
/* The native program and a board are never put away, so they need no table: the
 * gem is there for a sleep to mean the same on both sides of a move. */
#include <sys/time.h>

double
fmrb_edge_sleep_now(void)
{
  struct timeval tv;
  gettimeofday(&tv, NULL);
  return tv.tv_sec * 1000.0 + tv.tv_usec / 1000.0;
}

void
fmrb_edge_sleep_begin(mrb_state *mrb, const void *task, double until_ms)
{
}

void
fmrb_edge_sleep_end(mrb_state *mrb, const void *task)
{
}
#endif

/* Whether a Task has not ended. For the firmware. */
mrb_bool
fmrb_edge_sleep_task_lives(mrb_state *mrb, const void *task)
{
  static const uint8_t queues[] = {
    MRB_TASK_QUEUE_READY, MRB_TASK_QUEUE_WAITING, MRB_TASK_QUEUE_SUSPENDED,
  };
  for (size_t i = 0; i < sizeof(queues); i++) {
    for (mrb_task *t = mrb->task.queues[queues[i]]; t; t = t->next) {
      if (t == task) return TRUE;
    }
  }
  return FALSE;
}

/* NULL outside any Task. */
static const void*
running_task(mrb_state *mrb)
{
  return mrb->c == mrb->root_c ? NULL : mrb_task_running(mrb);
}

static mrb_value
sleep_now(mrb_state *mrb, mrb_value self)
{
  return mrb_float_value(mrb, fmrb_edge_sleep_now());
}

static mrb_value
sleep_begin(mrb_state *mrb, mrb_value self)
{
  mrb_float until;
  mrb_get_args(mrb, "f", &until);
  fmrb_edge_sleep_begin(mrb, running_task(mrb), until);
  return mrb_nil_value();
}

static mrb_value
sleep_end(mrb_state *mrb, mrb_value self)
{
  fmrb_edge_sleep_end(mrb, running_task(mrb));
  return mrb_nil_value();
}

void
mrb_mruby_edge_long_sleep_gem_init(mrb_state *mrb)
{
  struct RClass *m = mrb_define_module(mrb, "FmrbLongSleep");
  mrb_define_module_function(mrb, m, "now", sleep_now, MRB_ARGS_NONE());
  mrb_define_module_function(mrb, m, "begin_until", sleep_begin, MRB_ARGS_REQ(1));
  mrb_define_module_function(mrb, m, "end_now", sleep_end, MRB_ARGS_NONE());
}

void
mrb_mruby_edge_long_sleep_gem_final(mrb_state *mrb)
{
}
