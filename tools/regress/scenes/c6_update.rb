# frozen_string_literal: true
#
# The update of the ESP32-C6's firmware from the desktop
# (main/ruby/kernel/system_desktop/c6_update.rb, doc/c6_update): what is
# offered, the question, the panel while it runs and what is told after, per
# language. The app is c6_notice.rb's; the file, the progress and the result
# are the scene's (env.extra[:c6_file], [:c6_status], [:c6_done]).

Regress.app "c6_update", nil do
  on { |t| t.family == "modern" }
  window fullscreen: true, any_size: true, name: "desktop"
  klass "SystemDesktopApp"
  inline { C6NoticeScene.define }

  %w[en ja].each do |lang|
    # Too old, with a file: from the notice to the restart. The keys: Enter
    # alone does nothing but close, Left picks the update.
    scene "from_notice_#{lang}", lang: lang do |s|
      extra = s.env.extra
      extra[:c6] = [2, "1.4.1", 2]
      extra[:c6_file] = "2.12.13"
      s.start
      extra[:c6_notice] = 2
      s.update
      s.mark("Left, Enter")
      s.key :left
      s.key :enter
      s.mark("Enter: no")
      s.key :enter
      s.mark("asked for: #{extra[:c6_asked].inspect}")
      s.app.c6_open_dialog(2)
      s.key :left
      s.key :enter
      s.key :left
      extra[:c6_status] = "checking 0 0"
      s.key :enter
      s.mark("asked for: #{extra[:c6_asked].inspect}")
      extra[:c6_status] = "sending 0 0"
      s.update
      extra[:c6_status] = "sending 43 0"
      s.update
      s.mark("keys and clicks do nothing")
      s.key :esc
      s.key :enter
      s.click(100, 100)
      extra[:c6_status] = "restarting 100 0"
      s.update
    end

    # The Network dialog of a C6 that fits, with a file of another version
    scene "from_network_#{lang}", lang: lang do |s|
      extra = s.env.extra
      extra[:c6] = [1, "2.12.1", 2]
      extra[:c6_file] = "2.12.13"
      s.start
      s.app.open_network_dialog
      s.mark("Update")
      s.app.handle_network_dialog_widget(:net_c6)
      s.mark("Esc: no")
      s.key :esc
    end

    # Linked, but gives no version: the notice, the question, and the Network
    # dialog of one whose WiFi works all the same
    scene "unread_#{lang}", lang: lang do |s|
      extra = s.env.extra
      extra[:c6] = [5, "", 2]
      extra[:c6_file] = "2.12.13"
      s.start
      extra[:c6_notice] = 5
      s.update
      s.mark("Left, Enter")
      s.key :left
      s.key :enter
      s.mark("Left, Enter")
      s.key :left
      extra[:c6_status] = "checking 0 0"
      s.key :enter
      s.mark("asked for: #{extra[:c6_asked].inspect}")
      extra[:c6_status] = "unsure 100 8"
      s.update
      s.key :enter
      [[4, ""], [4, "0.0.6"]].each do |state, version|
        s.mark("Network: #{state} #{version.inspect}")
        extra[:c6] = [state, version, 2]
        s.app.open_network_dialog
        s.app.close_network_dialog
      end
    end

    scene "results_#{lang}", lang: lang do |s|
      extra = s.env.extra
      extra[:c6] = [1, "2.12.13", 2]
      s.start
      [["2.12.13", "2.12.13"], ["2.12.1", "2.12.13"], ["", "2.12.13"]].each do |now, sent|
        s.mark("sent #{sent}, runs #{now.inspect}")
        extra[:c6] = [1, now, 2]
        extra[:c6_done] = sent
        s.update
        s.key :enter
      end
      extra[:c6] = [1, "2.12.1", 2]
      [["refused", 4], ["failed", 6], ["unsure", 8]].each do |state, code|
        s.mark("#{state} #{code}")
        extra[:c6_file] = "2.12.13"
        s.app.open_network_dialog
        s.app.close_network_dialog
        s.app.c6_update_begin
        extra[:c6_status] = "#{state} 0 #{code}"
        s.update
        s.key :enter
      end
    end
  end
end
