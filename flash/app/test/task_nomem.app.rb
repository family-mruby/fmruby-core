# A Task the program made runs its VM pool dry and ends by NoMemoryError,
# which it does not handle (doc/archive/launcher_curation, TE1). The base tells it
# without making anything in the VM (mrb_task_ended_by_exception in
# main/app/fmrb_app.c): the log has the pool line
#   [task_nomem] VM pool at NoMemoryError: total=.. used=.. largest_free=..
# then
#   [task_nomem] Task eater ended: NoMemoryError: Out of memory
# and the desktop shows its error dialog. What the Task held is garbage
# once it has ended, so the app goes on: the counter keeps moving.

class TaskNomemApp < FmrbApp
  CHUNK = 2048

  def on_create
    @ticks = 0
    Log.info("task_nomem: start")
    Task.new(name: "eater") do
      sleep_ms(500)
      kept = []
      loop do
        kept << "x" * CHUNK
      end
    end
  end

  def on_update
    @ticks += 1
    clear_user_area
    @gfx.draw_text(8, 8, "task_nomem alive #{@ticks}", theme_fg)
    @gfx.present
    500
  end
end
