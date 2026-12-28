# The moment an app is given before it is suspended (doc/arm_pilot_window).
#
# An app that loses the keyboard is told so (on_blur, tell_app_focus). When the
# same step also suspends it -- Ctrl+Tab out of a fullscreen app, a fullscreen
# app coming up over the window in use -- its task used to stop before it could
# read that, and what it was moving went on until something else noticed.
#
# So the app that has the keyboard is not suspended at once. The rest of the
# kernel does not wait: the bookkeeping (@fs_stack, @suspended_pids, the parked
# app, the keyboard) is changed right away as before, and only what changes the
# picture is put aside, in its order: suspending and resuming apps, and the
# display's screen mode. It is done as one, by settle_park:
#   - when the app says that it has read everything sent before "before_park"
#     (its base answers "park_ready", after its drawing reached the display), or
#   - PARK_WAIT_MS later, for one that is busy or stuck, or
#   - before anything else changes the same things (a second Ctrl+Tab, another
#     fullscreen app, an app that ended).
# Until then the old picture stays, drawn by the app that is still the one on
# screen; nothing it draws can come out over the next one.
#
# Only one app waits at a time: only one has the keyboard. The runtimes without
# a Ruby base know neither message and are suspended at once.
module ParkWaitMixin
  # Together with the kernel's own work this has to stay within 100 ms.
  PARK_WAIT_MS = 80

  # What is put aside, one Integer each: pid * 4 + one of these.
  PARK_SUSPEND = 0
  PARK_RESUME = 1
  PARK_TAKE_SCREEN = 2  # the screen mode of the app about to come up
  PARK_GIVE_SCREEN = 3  # the screen mode of what is on top afterwards

  def park_wait_init
    @park_wait_pid = -1    # the app that is given its moment, -1: none
    @park_wait_until = 0
    @park_wait_seq = 0     # tells this wait's answer from a late one
    @park_wait_asked = false
    @park_wait_ops = []
    @blurred_pid = -1      # the last on_blur that went out, and when
    @blurred_at = 0
    nil
  end

  def park_waiting?
    @park_wait_pid >= 0
  end

  # +pid+ is about to be suspended: from here to settle_park, suspend_app,
  # resume_app and the screen mode are put aside. Does nothing when it has not
  # just lost the keyboard, nor for an app that would not answer.
  def begin_park_wait(pid)
    return nil if pid.nil? || pid < 0 || pid == @desktop_pid
    return nil if app_suspended?(pid) || pid == @parked_fullscreen_pid
    now = Machine.board_millis
    from = now
    if pid != @focus_app_pid
      # Told a moment ago (the keyboard moved at the launch of what comes up).
      return nil if pid != @blurred_pid || now - @blurred_at >= PARK_WAIT_MS
      from = @blurred_at
    end
    update_window_list(false)
    return nil unless window_has_pid?(pid)
    ruby_base = long_press_runtime?(pid)
    return nil unless ruby_base
    @park_wait_pid = pid
    @park_wait_until = from + PARK_WAIT_MS
    @park_wait_seq += 1
    @park_wait_asked = false
    @park_wait_ops = []
    nil
  end

  # The same for whoever has the keyboard now, or had it a moment ago, when
  # +pid+ is about to cover it.
  def begin_park_wait_under(pid)
    last = @focus_app_pid
    last = @blurred_pid if last < 0 || last == pid || last == @desktop_pid
    begin_park_wait(last) if last != pid
    nil
  end

  def put_aside(pid, what)
    @park_wait_ops << pid * 4 + what
    nil
  end

  # Do what was put aside, now. +gone+: an app that has ended; its task is on
  # its way out and must not be suspended in the middle of that.
  def settle_park(gone = -1)
    return nil if @park_wait_pid < 0
    @park_wait_pid = -1
    ops = @park_wait_ops
    @park_wait_ops = []
    i = 0
    while i < ops.size
      pid = ops[i] / 4
      what = ops[i] % 4
      i += 1
      if what == PARK_TAKE_SCREEN
        take_screen_mode(pid)
      elsif what == PARK_GIVE_SCREEN
        give_screen_mode
      elsif pid == gone
        next
      elsif what == PARK_SUSPEND
        suspend_app(pid)
      else
        resume_app(pid)
      end
    end
    nil
  end

  # After every message and on the tick, once tell_app_focus has run: the
  # question goes behind the on_blur, and the time is watched.
  def tick_park_wait
    pid = @park_wait_pid
    return nil if pid < 0
    if Machine.board_millis >= @park_wait_until
      Log.info("PID #{pid} did not answer in #{PARK_WAIT_MS} ms, suspending it")
      settle_park
      return nil
    end
    return nil if @park_wait_asked
    i = 0
    while i < @focus_notes.size
      return nil if @focus_notes[i] / 2 == pid
      i += 1
    end
    ask = MessagePack.pack({ "cmd" => "before_park", "seq" => @park_wait_seq })
    @park_wait_asked = _try_send_raw_message(pid, FmrbConst::MSG_TYPE_APP_CONTROL, ask)
    nil
  end

  def note_park_ready(pid, seq)
    settle_park if pid == @park_wait_pid && seq == @park_wait_seq
    nil
  end

  # How long the kernel may wait for its next message.
  def message_wait_ms
    return @tick if @park_wait_pid < 0
    left = @park_wait_until - Machine.board_millis
    left = 0 if left < 0
    left < @tick ? left : @tick
  end
end
