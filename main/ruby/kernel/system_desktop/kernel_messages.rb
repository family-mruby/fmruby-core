# What the kernel tells SystemDesktopApp (on_control), and the questions the
# desktop asks and answers itself on its confirm dialog.
#
# Part of the class itself, not a mixin (system_desktop.app.rb says why). It
# is loaded first, so a constant defined here may not use the class's others.

class SystemDesktopApp < FmrbApp
  def on_control(msg)
    if msg["cmd"] == "file_select"
      open_file_selector(msg["requester_pid"], msg["mode"] || "open", (msg["dir"] || "").to_s,
                         (msg["app"] || "").to_s, (msg["types"] || "").to_s, (msg["name"] || "").to_s)
    elsif msg["cmd"] == "show_error"
      # The startup app failed. The dialog needs a desktop behind it, and
      # this is the failure direct boot exists to survive.
      end_direct_boot
      clear_starting
      err = FmrbApp.last_error
      if err
        open_error_dialog(err[:name] || "Unknown", err[:error] || "Unknown error",
                          err[:path] || "", err[:line] || 0)
      end
    elsif msg["cmd"] == "app_starting"
      # An app is being spawned. Loading and compiling its script takes
      # seconds on the device, and until now the screen said nothing about it.
      # The kernel decides who gets one (never a headless app) and clears it
      # again through "app_started"; @starting_at is only the backstop for a
      # clear that never arrives.
      @starting_name = msg["name"] || ""
      @starting_at = Machine.board_millis
      if @direct_boot
        # Same message, better name: the kernel knows what it actually
        # spawned. Redraw the notice, NOT the desktop -- drawing the desktop
        # here is the flash direct boot removes.
        draw_direct_boot
      else
        update_composite_regions
        draw_foreground if @boot_anim_state == :done
      end
    elsif msg["cmd"] == "app_started"
      if @direct_boot
        # The app has its canvas. The kernel sends this BEFORE it hands over
        # the screen and suspends us (on_app_started clears the indicator
        # first on purpose, so a fast app cannot leave the raise queued), so
        # painting the desktop here would show it one moment before the app
        # covers it. Keep waiting -- but not for another 25 s: from here the
        # app either takes the screen or never will.
        #
        # Take the notice off the canvas though. It has said what it had to
        # say, and leaving it there means it is still on the foreground layer
        # underneath the app: it was seen again for an instant when the app
        # exited, before the desktop repainted over it.
        @starting_name = nil
        @starting_at = nil
        @gfx.clear(0x01)
        @gfx.present
        @direct_boot_until = Machine.board_millis + DIRECT_BOOT_GRACE_MS
      else
        clear_starting
      end
    elsif msg["cmd"] == "apps_changed"
      # A process started or ended. The taskbar used to pick this up on its own
      # once-a-second poll, so an app's icon appeared up to a second after its
      # window did. update_taskbar_apps still gates on ps_gen, so a redundant
      # notification costs one counter read.
      #
      # The list is kept current either way, but nothing is painted until the
      # boot animation is done: it owns the foreground canvas (black, revealed
      # by the iris) and finish_boot_animation draws the real one. Painting
      # here put the menu bar and taskbar on screen before the logo appeared.
      rebuilt = update_taskbar_apps
      draw_foreground if rebuilt && @boot_anim_state == :done && !@direct_boot
    elsif msg["cmd"] == "rshell_state"
      rshell_state_changed(msg)  # the remote shell's mark (rshell_mark.rb)
    elsif msg["cmd"] == "apps_installed"
      # An app came over Asterism and was placed in /app/usr (doc/wasm_apps
      # W6): the launcher reads /app again, now when it is open, else the
      # next time it opens.
      launcher_apps_changed(msg["name"].to_s)
    elsif msg["cmd"] == "focus_changed"
      # The kernel reports every focus move (spawn, Ctrl+Tab, a click on a
      # window, an app exiting). Before this the taskbar only knew about its
      # own clicks, so the white frame around the focused icon was usually
      # missing or stuck on whatever was clicked last.
      pid = msg["pid"]
      if pid != @taskbar_focused_pid
        @taskbar_focused_pid = pid
        draw_foreground if @boot_anim_state == :done && !@direct_boot
      end
      direct_boot_focus(pid)
      # An app the keyboard went to gives it back while the C6 is updated.
      c6_update_hold if c6_update_busy? && pid != FmrbConst::PROC_ID_SYSTEM_APP
    elsif msg["cmd"] == "spawn_failed"
      # The kernel says why (it has the spawner's error code); this used to
      # blame a missing .toml whatever the cause. In the user's language.
      open_error_dialog(msg["app"] || "Unknown", spawn_failed_text(msg))
    elsif msg["cmd"] == "confirm_dialog"
      # Build callback data hash from message fields
      cb_data = {}
      msg.each do |k, v|
        next if k == "cmd" || k == "message" || k == "on_yes_cmd"
        cb_data[k] = v
      end
      open_confirm_dialog(msg["message"], msg["on_yes_cmd"], cb_data)
    elsif msg["cmd"] == "close_confirm"
      # A long press on a frameless window (doc/frameless_window/ W3b): ask
      # "Close <name>?"; Yes sends "close_confirmed" back to the kernel, which
      # gives the app its quit request. No and a click outside do nothing.
      # The answer's data is filled from the message's own values, the way
      # the confirm_dialog branch above builds it (one hash type for Spinel).
      cb_data = {}
      cb_data["close_pid"] = msg["pid"]
      cb_data["close_name"] = msg["name"]
      open_confirm_dialog(close_app_question(msg["name"].to_s), "close_confirmed",
                          cb_data)
    elsif msg["cmd"] == "window_menu"
      # A window's menu (doc/window_menu): the kernel says where and what.
      open_window_menu(msg)
    elsif msg["cmd"] == "wm_peers"
      window_menu_peers(msg)
    elsif msg["cmd"] == "wm_peer"
      window_menu_peer(msg)
    elsif msg["cmd"] == "checkpoint_result"
      # The answer to a Send to from the window menu (FmrbApp.move).
      window_menu_moved(msg)
    elsif msg["cmd"] == "do_reboot"
      Log.info("Desktop: do_reboot received, calling FmrbSystem.reboot")
      FmrbSystem.reboot
    elsif msg["cmd"] == "do_power"
      action = msg["action"].to_s
      Log.info("Desktop: do_power #{action}")
      FmrbSystem.power(action.to_sym) unless action.empty?
    elsif msg["cmd"] == "resize_preview_start" || msg["cmd"] == "resize_preview_update"
      was_active = @resize_preview_active
      @resize_preview_active = true
      @resize_preview_x = msg["x"] || 0
      @resize_preview_y = msg["y"] || 0
      @resize_preview_w = msg["w"] || 0
      @resize_preview_h = msg["h"] || 0
      # State edge only: disable region compositing once at drag start so
      # the preview outline is not clipped to the menu bar / overlay rects.
      update_composite_regions unless was_active
      draw_foreground
    elsif msg["cmd"] == "resize_preview_end"
      @resize_preview_active = false
      update_composite_regions
      draw_foreground
    end
    nil  # keep a concrete return: a branch (FmrbSystem.reboot) is noreturn, which
         # would otherwise make the if/elsif value void (Spinel)
  end

  # "Close <name>?" in the user's language.
  def close_app_question(name)
    question_with_name(:close_app_confirm, name)
  end

  # ---- Questions answered inside the desktop (ConfirmDialogMixin) ----

  # The File Manager's delete asks on the confirm dialog (L7c).
  def fmgr_ask_delete(message)
    open_local_confirm_dialog(message, :fmgr_delete)
    nil
  end

  # The file dialog's question before it saves over a file.
  def fsel_ask_overwrite(message)
    open_local_confirm_dialog(message, :fsel_overwrite)
    nil
  end

  def fsel_drop_question
    close_confirm_dialog
    nil
  end

  # The confirm dialog breaks a question into lines: room for a long file
  # name whole.
  def question_px
    ConfirmDialogMixin::CDLG_TEXT_W * 5
  end

  # The question is a dialog of its own here, not in the file dialog's panel.
  def fsel_question_inside?
    false
  end

  def confirm_local_yes(action)
    fsel_overwrite_confirmed if action == :fsel_overwrite
    fmgr_delete_confirmed if action == :fmgr_delete
    launcher_delete_confirmed if action == :lnc_delete
    c6_update_answered(action)
    nil
  end

  def confirm_local_no(action)
    fsel_overwrite_cancelled if action == :fsel_overwrite
    fmgr_delete_cancelled if action == :fmgr_delete
    launcher_delete_cancelled if action == :lnc_delete
    nil
  end
end
