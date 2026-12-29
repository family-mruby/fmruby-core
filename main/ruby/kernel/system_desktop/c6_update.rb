# The update of the wireless chip's firmware (the ESP32-C6 beside a P4) from a
# file on this board (doc/c6_update): offered in the notice that the C6 is too
# old or gives no version (c6_notice.rb) and in the Network dialog, asked
# about, followed while it is sent, and told about after the restart. Part of
# SystemDesktopApp itself (system_desktop.app.rb).
#
# The work and the file are C's (main/drivers/wifi/c6_update.h). Only for a
# firmware that speaks esp-hosted 2.x: every other desktop takes
# system_desktop_retro/c6_update.rb instead.
#
# While the C6 is sent its firmware the panel here is over everything and the
# overlay the kernel is told of is the whole screen with the keyboard
# (c6_update_busy? in notify_overlay_state and on_event), so nothing can be
# started or closed from the screen.
#
# The words are here, not in i18n.rb: they are made only when shown.
class SystemDesktopApp < FmrbApp
  # The charge an update needs on a battery (a board that tells it).
  C6U_BATTERY = 30
  C6U_W = 200
  C6U_H = 74
  C6U_TITLE_H = 14
  C6U_ROW_H = 20         # what the Network dialog grows by

  def setup_c6_update
    @c6u_busy = false
    @c6u_file = ""       # the version of the file, while something offers it
    @c6u_state = ""
    @c6u_percent = 0
    nil
  end

  def c6_update_busy?
    @c6u_busy
  end

  def c6_update_ja?
    FmrbI18n.lang == "ja"
  end

  def c6_update_title
    c6_update_ja? ? "無線チップ (C6)" : "Wireless chip (C6)"
  end

  # ---- What is offered ----

  # The notice about the C6 (c6_notice.rb), with the update when there is a
  # file for it: true when it was shown here.
  def c6_update_offer(text)
    @c6u_file = FmrbSystem.c6_update_file
    return false if @c6u_file == ""
    ja = c6_update_ja?
    open_choice_dialog(c6_update_title, text, :c6_offer, ja ? "更新" : "Update", ja ? "閉じる" : "Close")
    true
  end

  # What the notice says more when there is none.
  def c6_update_how
    if c6_update_ja?
      "\n「C6 の更新付き」の Family mruby を入れるか、\n" \
        "SD カードの c6 フォルダに esp32c6-hosted.bin を置いてください。"
    else
      "\nInstall the Family mruby \"with the C6 update\",\n" \
        "or put esp32c6-hosted.bin in the folder c6 of an SD card."
    end
  end

  # The Network dialog: how much taller it is for the row, asked when it opens.
  def c6_update_net_h
    @c6u_file = FmrbSystem.c6_update_file
    @c6u_file == "" ? 0 : C6U_ROW_H
  end

  def c6_update_build_widgets
    label = c6_update_ja? ? "C6 を更新" : "Update C6"
    @ui.button(:net_c6, 0, 0, FmrbI18n.text_width(label) + 12, 16, label)
    @ui.set_visible(:net_c6, false)
    nil
  end

  def c6_update_show_widgets(on)
    @ui.set_visible(:net_c6, on && @c6u_file != "")
    nil
  end

  def c6_update_draw_net_row(x, y)
    return nil if @c6u_file == ""
    w = @ui.find(:net_c6).w
    v = FmrbSystem.c6_version
    v = c6_update_ja? ? "不明" : "unknown" unless c6_version_read?(v)
    @ui.move(:net_c6, x + 8, y, w, 16)
    @gfx.draw_text(x + 14 + w, y + 4, "#{v} -> #{@c6u_file}",
                   FmrbConst::THEME_TEXT, FmrbConst::THEME_WINDOW_BG, mixed: true)
    nil
  end

  # ---- The question ----

  def c6_update_ask
    v = FmrbSystem.c6_version
    unless c6_version_read?(v)
      v = c6_update_ja? ? "確認できません (古い可能性があります)" : "cannot be read (it may be old)"
    end
    if c6_update_ja?
      text = "無線チップ (C6) を更新しますか?\n今のバージョン: #{v}\n新しいバージョン: #{@c6u_file}\n" \
             "約 20 秒かかります。\n途中で電源を切らないでください。\n" \
             "終わると端末が再起動し、\n開いているアプリは閉じます。"
      open_choice_dialog(FmrbI18n.t(:confirm), text, :c6_go, "更新", "やめる")
    else
      text = "Update the wireless chip (C6)?\nVersion now: #{v}\nNew version: #{@c6u_file}\n" \
             "It takes about 20 seconds. Do not turn the power off.\n" \
             "Then this device restarts, and open apps are closed."
      open_choice_dialog(FmrbI18n.t(:confirm), text, :c6_go, "Update", "Cancel")
    end
    nil
  end

  # From confirm_local_yes: the question's answers and the offer's.
  def c6_update_answered(action)
    if action == :c6_offer
      c6_update_ask
    elsif action == :c6_go
      c6_update_begin
    end
    nil
  end

  def c6_update_begin
    level = FmrbApp.battery_level
    if level && level < C6U_BATTERY && !FmrbApp.battery_charging?
      c6_update_tell(c6_update_ja? ? "電池の残りが少ないため、更新を始めません。\nUSB で給電するか、#{C6U_BATTERY}% 以上に充電してください。" \
                                   : "The battery is too low to begin.\nConnect USB power, or charge it to #{C6U_BATTERY}%.")
      return nil
    end
    Log.info("Desktop: C6 update to #{@c6u_file} asked for")
    unless FmrbSystem.c6_update_start(@c6u_file)
      c6_update_failed("refused", 9)
      return nil
    end
    @c6u_busy = true
    @c6u_state = "checking"
    @c6u_percent = 0
    c6_update_hold
    update_composite_regions
    draw_foreground
    nil
  end

  # ---- While it runs ----

  # The whole screen and the keyboard are the panel's (again after the kernel
  # moved the focus: kernel_messages.rb).
  def c6_update_hold
    notify_overlay_state(true, 0, 0, @window_width, @window_height, true, true)
    nil
  end

  # From on_update, every time.
  def tick_c6_update
    return nil unless @c6u_busy
    part = FmrbSystem.c6_update_status.split(" ")
    return nil if part.size < 3
    state = part[0].to_s
    percent = part[1].to_s.to_i
    if state == "refused" || state == "failed" || state == "unsure"
      @c6u_busy = false
      update_composite_regions
      c6_update_failed(state, part[2].to_s.to_i)
    elsif state != @c6u_state || percent != @c6u_percent
      @c6u_state = state
      @c6u_percent = percent
      draw_c6_update
      @gfx.present
    end
    nil
  end

  def c6_update_x
    (@window_width - C6U_W) / 2
  end

  def c6_update_y
    (@window_height - C6U_H) / 2
  end

  def c6_update_regions(regions)
    round_panel_regions(regions, c6_update_x, c6_update_y, C6U_W, C6U_H) if @c6u_busy
    nil
  end

  def draw_c6_update
    return nil unless @c6u_busy
    ja = c6_update_ja?
    x = c6_update_x
    y = c6_update_y
    bg = FmrbConst::THEME_WINDOW_BG
    ink = FmrbConst::THEME_TEXT
    draw_panel_frame(x, y, C6U_W, C6U_H, C6U_TITLE_H, bg, FmrbConst::THEME_MENU_BG)
    @gfx.draw_text(x + 4, y + 3, c6_update_title, FmrbConst::THEME_TEXT_LIGHT, FmrbConst::THEME_MENU_BG, mixed: true)
    if @c6u_state == "checking"
      text = ja ? "ファイルを調べています" : "Checking the file"
    elsif @c6u_state == "restarting"
      text = ja ? "終わりました。再起動します" : "Done. Restarting"
    else
      text = ja ? "更新しています" : "Updating"
    end
    @gfx.draw_text(x + 8, y + 20, text, ink, bg, mixed: true)
    w = C6U_W - 16 - 30
    @gfx.draw_rect(x + 8, y + 34, w, 10, ink)
    fill = (w - 4) * @c6u_percent / 100
    @gfx.fill_rect(x + 10, y + 36, fill, 6, ConfirmDialogMixin::CDLG_BTN_YES) if fill > 0
    label = "#{@c6u_percent}%"
    @gfx.draw_text(x + C6U_W - 8 - FmrbI18n.text_width(label), y + 35, label, ink, bg)
    @gfx.draw_text(x + 8, y + 54, ja ? "電源を切らないでください。" : "Do not turn the power off.", ink, bg, mixed: true)
    nil
  end

  # ---- What came of it ----

  def c6_update_tell(text)
    ja = c6_update_ja?
    open_choice_dialog(c6_update_title, text, :c6_told, "", ja ? "閉じる" : "Close")
    nil
  end

  def c6_update_failed(state, code)
    ja = c6_update_ja?
    text = ja ? "C6 を更新できませんでした。\n理由: " : "The C6 was not updated.\nReason: "
    text += c6_update_reason(code) + "\n"
    if state == "unsure"
      text += ja ? "C6 の状態を確認できません。\n端末を再起動してください。" \
                 : "It is not known which firmware the C6 has now. Please restart this device."
    else
      text += ja ? "C6 は元のファームのままです。" : "The C6 still has the firmware it had."
    end
    c6_update_tell(text)
    nil
  end

  # The numbers are c6_update.h's (c6_update_why_t).
  def c6_update_reason(code)
    ja = c6_update_ja?
    case code
    when 1 then ja ? "ファイルが見つかりません。" : "the file was not found."
    when 2 then ja ? "ファイルを読めません。" : "the file cannot be read."
    when 3 then ja ? "この C6 には使えないファイルです。" : "the file is not for this device's C6."
    when 4 then ja ? "ファイルが壊れています。" : "the file is damaged."
    when 5 then ja ? "C6 が更新を始められませんでした。" : "the C6 could not begin."
    when 6 then ja ? "C6 が途中で受け取りを止めました。" : "the C6 stopped taking the data."
    when 7 then ja ? "C6 が新しいファームを断りました。" : "the C6 did not accept the firmware."
    when 8 then ja ? "C6 が切り替えに応答しません。" : "the C6 did not answer the switch to the new one."
    when 9 then ja ? "更新を始められませんでした。" : "it could not be started."
    else ja ? "分かりません。" : "not known."
    end
  end

  # From tick_c6_notice, once a second with nothing else up: what became of an
  # update before the restart, once. True when it was shown.
  def c6_update_tell_done
    sent = FmrbSystem.c6_update_done
    return false if sent == ""
    ja = c6_update_ja?
    v = FmrbSystem.c6_version
    Log.info("Desktop: C6 update to #{sent}: it runs #{v == "" ? "?" : v}")
    if v == sent
      text = ja ? "C6 を更新しました。\nバージョン: #{v}" : "The C6 was updated.\nVersion: #{v}"
    elsif v == ""
      text = ja ? "更新した C6 のバージョンを確認できません。\n送ったバージョン: #{sent}" \
                : "The C6's version cannot be read after the update.\nVersion sent: #{sent}"
    else
      text = ja ? "C6 のバージョンが新しくなっていません。\n今のバージョン: #{v}\n送ったバージョン: #{sent}" \
                : "The C6 does not run the new version.\nVersion now: #{v}\nVersion sent: #{sent}"
    end
    c6_update_tell(text)
    true
  end
end
