# Runs a fixed list of apps one after another on a board, for comparing two
# firmware builds there without anyone at the board and without WiFi: put it
# in /etc/system_conf.toml as startup_app and read the serial log.
# Each app is asked of the kernel ("spawn"), left running for its time (long
# enough for two of the 10 s VM pool dumps, "fmrb_app:" lines), then asked to
# end ("kill"). The log has "board_tour: <path> pid <n>" and
# "board_tour: end <path>" around each, and "board_tour: done" at the end.
# The last app (the timed workloads) is left running.

class BoardTourApp < FmrbApp
  STEPS = [
    ["", 25_000],                                  # the desktop alone
    ["/app/demo/kamon.app.rb", 25_000],
    ["/app/demo/mml.app.rb", 25_000],
    ["/app/game/flappy.app.rb", 25_000],
    ["/app/test/rand_check.app.rb", 6_000],
    ["/app/test/task_turns.app.rb", 12_000],
    ["/app/test/vm_methods_bench.app.rb", 0]       # left running
  ]

  def on_create
    clear_user_area
    @gfx.draw_text(4, 4, "board_tour", theme_fg)
    @gfx.present
    @i = -1
    @pid = nil
    @due = Machine.board_millis + 5_000   # let the desktop settle
    Log.info("board_tour: start")
  end

  def on_control(msg)
    if msg["cmd"] == "spawn_result"
      @pid = msg["pid"]
      Log.info("board_tour: #{msg["app"]} pid #{@pid}")
    end
  end

  def on_update
    return 500 if Machine.board_millis < @due
    finish_current
    @i += 1
    if @i >= STEPS.length
      @due = Machine.board_millis + 3_600_000
      return 1000
    end
    path, ms = STEPS[@i]
    if path.empty?
      Log.info("board_tour: idle #{ms} ms")
    else
      send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL,
        {"cmd" => "spawn", "app_name" => path})
    end
    if ms == 0
      Log.info("board_tour: done (#{path} left running)")
      @i = STEPS.length
      @pid = nil
      @due = Machine.board_millis + 3_600_000
    else
      @due = Machine.board_millis + ms
    end
    500
  end

  private

  def finish_current
    return if @i < 0 || @i >= STEPS.length
    path = STEPS[@i][0]
    return if path.empty?
    if @pid
      send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL,
        {"cmd" => "kill", "pid" => @pid})
    end
    Log.info("board_tour: end #{path}")
    @pid = nil
  end
end
