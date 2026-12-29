# When the wireless chip (the ESP32-C6 beside a P4) cannot be used with this
# firmware (doc/wifi_latency): a dialog once per boot, the state in the
# Network dialog, the version in About, and the reason again where the user
# asks for a radio. A C6 that is too old, or gives no version, can be updated
# from the notice when there is a file for it (c6_update.rb). Part of
# SystemDesktopApp itself (system_desktop.app.rb).
#
# The states and which of them are told are C's (main/drivers/wifi/c6_judge.h).
# FmrbSystem.c6_state is -1 on a machine without a C6, and nothing here shows
# then. A Retro desktop takes system_desktop_retro/c6_notice.rb instead.
#
# The words are here, not in i18n.rb: they are made only when shown.
class SystemDesktopApp < FmrbApp
  C6_OLD     = 2
  C6_NEW     = 3
  C6_SUSPECT = 5
  C6_NO_LINK = 6

  # From on_update, once a second. The notice waits until nothing else is up.
  def tick_c6_notice
    return nil if desktop_overlay_open? || c6_update_busy?
    return nil if c6_update_tell_done
    st = FmrbSystem.c6_notice
    c6_open_dialog(st) if st > 0
    nil
  end

  # Asked for a radio that cannot be used: the reason again, and true.
  def c6_refuses?
    st = FmrbSystem.c6_state
    return false unless st == C6_OLD || st == C6_NEW || st == C6_NO_LINK
    c6_open_dialog(st)
    true
  end

  def c6_open_dialog(st)
    Log.info("Desktop: C6 notice #{st}")
    text = c6_text(st)
    if st == C6_OLD || st == C6_SUSPECT
      return nil if c6_update_offer(text)
      # A firmware that speaks esp-hosted 1.x has no update to put a file for
      text += c6_update_how if FmrbSystem.c6_line >= 2
    end
    open_error_dialog(FmrbI18n.lang == "ja" ? "無線" : "Wireless", text)
    nil
  end

  # Lines of at most 127 bytes: one draw_text carries no more, and the dialog
  # wraps by width only.
  def c6_text(st)
    ja = FmrbI18n.lang == "ja"
    ver = FmrbSystem.c6_version
    need = "#{FmrbSystem.c6_line}.x"
    if st == C6_OLD || st == C6_NEW
      if ja
        head = st == C6_OLD ? "無線チップ (C6) のバージョンが古いため、\n" : "無線チップ (C6) のバージョンのほうが新しいため、"
        text = head + "WiFi と Bluetooth を使えません。\n今のバージョン: #{ver}\n必要なバージョン: #{need}"
        text += "\nFamily mruby を新しいバージョンに更新してください。" if st == C6_NEW
      else
        head = st == C6_OLD ? "too old" : "newer than this firmware"
        text = "WiFi and Bluetooth cannot be used: the wireless chip (C6) is #{head}.\nIts version: #{ver}\nNeeded: #{need}"
        text += "\nPlease update Family mruby to a newer version." if st == C6_NEW
      end
      text
    elsif st == C6_NO_LINK
      if ja
        "無線チップ (C6) が応答しません。WiFi と Bluetooth を使えません。\n端末の電源を入れ直してください。"
      else
        "The wireless chip (C6) does not answer. WiFi and Bluetooth cannot be used.\n" \
          "Please turn the power off and on again."
      end
    elsif ja
      "WiFi がつながりません。\n無線チップ (C6) のバージョンを\n確認できません。古い可能性があります。\n" \
        "端末を再起動してみてください。"
    else
      "WiFi does not connect. The version of the wireless chip (C6) cannot be read; it may be old.\n" \
        "Please try restarting."
    end
  end

  # 0.x is what a C6 that does not know the question gives.
  def c6_version_read?(ver)
    ver != "" && !ver.start_with?("0.")
  end

  # A few words for the Network dialog and Config, "" without a C6.
  def c6_label
    st = FmrbSystem.c6_state
    return "" if st < 0
    ja = FmrbI18n.lang == "ja"
    ver = FmrbSystem.c6_version
    if st == C6_OLD
      ja ? "C6: 古い (#{ver})" : "C6: too old (#{ver})"
    elsif st == C6_NEW
      ja ? "C6: 新しい (#{ver})" : "C6: too new (#{ver})"
    elsif st == C6_NO_LINK
      ja ? "C6: 応答なし" : "C6: no answer"
    elsif !c6_version_read?(ver)
      ja ? "C6: 不明" : "C6: unknown"
    else
      "C6: #{ver}"
    end
  end

  # What Config says when Bluetooth was turned on and cannot be: "" if it can.
  def c6_config_note
    st = FmrbSystem.c6_state
    return "" unless st == C6_OLD || st == C6_NEW || st == C6_NO_LINK
    " (#{c6_label})"
  end

  # About: its rows (0 without a C6), and the row.
  def c6_about_rows
    FmrbSystem.c6_state < 0 ? 0 : 1
  end

  def c6_draw_about_row(x, y)
    ver = FmrbSystem.c6_version
    ver = FmrbI18n.lang == "ja" ? "不明" : "unknown" if ver == ""
    @gfx.draw_text(x + 10, y, "C6 Ver", ABOUT_LABEL, ABOUT_BG)
    @gfx.draw_text(x + 70, y, ver, ABOUT_TEXT, ABOUT_BG, mixed: true)
    nil
  end
end
