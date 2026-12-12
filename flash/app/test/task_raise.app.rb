# A Task the program made ends by an exception it does not handle
# (doc/archive/launcher_curation, TE1). The scheduler keeps such an exception as the
# Task's result; the base tells it (mrb_task_ended_by_exception in
# main/app/fmrb_app.c): the log has
#   [task_raise] Task raiser ended: RuntimeError: task_raise: on purpose
# and the desktop shows its error dialog. The app goes on: the counter in
# its window keeps moving.

class TaskRaiseApp < FmrbApp
  def on_create
    @ticks = 0
    Log.info("task_raise: start")
    Task.new(name: "raiser") do
      sleep_ms(500)
      raise "task_raise: on purpose"
    end
  end

  def on_update
    @ticks += 1
    clear_user_area
    @gfx.draw_text(8, 8, "task_raise alive #{@ticks}", theme_fg)
    @gfx.present
    500
  end
end
