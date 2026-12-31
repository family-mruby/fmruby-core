# SystemDesktopApp's start indicator: the plate that says an app is starting,
# and the wait for a fullscreen startup app (direct boot).
#
# Part of the class itself, not a mixin (system_desktop.app.rb says why). It
# is loaded first, so a constant defined here may not use the class's others.

class SystemDesktopApp < FmrbApp
  # ---- Start indicator ----
  #
  # Raised by the kernel when a spawn begins and taken down when the app has
  # its canvas ("app_started"), when it fails ("show_error") or when it dies
  # (the kernel clears it). This timeout is the backstop for a clear that
  # never arrives: it must never be possible to leave the plate on screen.
  STARTING_TIMEOUT_MS = 25000
  # How much longer direct boot waits once the app has told us it has a
  # canvas. Up to that point it may still be compiling and the full
  # STARTING_TIMEOUT_MS applies; afterwards, either the kernel is about to
  # suspend this task (the app took the screen) or the .app.toml said
  # fullscreen and the app did not, and nobody should stare at a plate for
  # 25 s over that.
  DIRECT_BOOT_GRACE_MS = 2000
  STARTING_H = 20
  STARTING_PAD = 8

  # Where the plate goes. Under the menu bar normally; in the middle of the
  # screen while direct boot waits, because there is nothing else on screen
  # for it to belong to. update_composite_regions asks the same question, so
  # the region always follows the plate.
  def starting_plate_y
    return STARTING_Y unless @direct_boot
    (@window_height - STARTING_H) / 2
  end

  def clear_starting
    return unless @starting_name
    @starting_name = nil
    @starting_at = nil
    update_composite_regions
    draw_foreground if @boot_anim_state == :done
  end

  # Stop waiting for the fullscreen startup app and give the desktop it was
  # standing in for. Every way out of direct boot comes through here: the app
  # gave the screen back (direct_boot_focus), it failed, it started but never
  # took the screen, or nothing happened at all.
  def end_direct_boot
    return unless @direct_boot
    @direct_boot = false
    @direct_boot_until = nil
    @starting_name = nil
    @starting_at = nil
    @composite_regions_enabled = true
    update_composite_regions
    draw_background
    draw_foreground
  end

  # The keyboard comes back to the desktop when the startup app ends or is put
  # aside with Ctrl+Tab. Nothing else says that this task was suspended in the
  # meantime: the kernel stops the task itself, and "app_started" may still
  # have been in the queue then, so that the grace time begins only now.
  def direct_boot_focus(pid)
    return unless @direct_boot && @starting_name.nil?
    end_direct_boot if pid == FmrbConst::PROC_ID_SYSTEM_APP
  end

  def tick_starting
    if @direct_boot
      return unless @direct_boot_until
      return if Machine.board_millis < @direct_boot_until
      Log.warn("Direct boot: #{@starting_name} never took the screen")
      end_direct_boot
      return
    end
    return unless @starting_at
    return if Machine.board_millis - @starting_at < STARTING_TIMEOUT_MS
    Log.warn("Start indicator timed out: #{@starting_name}")
    clear_starting
  end

  # A plate under the menu bar rather than a dialog: it is information, it
  # must not take the focus, and the foreground canvas is cleared and redrawn
  # whole, so taking it away is just not drawing it.
  def draw_starting
    label = "#{@starting_name} #{FmrbI18n.t(:starting)}"
    # Measured and drawn the way every localized label here is: mixed: true
    # puts ASCII on Font0 and the Japanese on misaki_8, and FmrbI18n.text_width
    # is the matching measurement.
    w = FmrbI18n.text_width(label) + STARTING_PAD * 2
    w = @window_width - 8 if w > @window_width - 8
    x = (@window_width - w) / 2
    y = starting_plate_y
    @gfx.fill_rect(x, y, w, STARTING_H, FmrbConst::THEME_WINDOW_BG)
    @gfx.draw_rect(x, y, w, STARTING_H, FmrbConst::THEME_BORDER)
    @gfx.draw_text(x + STARTING_PAD, y + 6, label,
                   FmrbConst::THEME_TEXT, FmrbConst::THEME_WINDOW_BG, mixed: true)
  end
end
