# frozen_string_literal: true
#
# stackchan_hello's screen (config/boards/stackchan/storage/app/tool/), the
# M5Stack StackChan's screen check: the title, the four colour bands and the
# Wi-Fi address / connecting / off. Only that board carries it.

Regress.app "stackchan_hello", "config/boards/stackchan/storage/app/tool/stackchan_hello.app.rb" do
  on { |t| t.name == "stackchan" }

  scene "connected" do |s|
    s.start
    s.run(1500)
  end

  scene "connecting" do |s|
    s.env.wifi = { connected: false, ssid: "fmrb-net", ip: "0.0.0.0", hostname: "fmruby-a1b2c3" }
    s.start
    s.run(1000)
    # Joins: the screen follows within a poll.
    s.env.wifi = { connected: true, ssid: "fmrb-net", ip: "192.0.2.10", hostname: "fmruby-a1b2c3" }
    s.run(1200)
  end

  scene "off" do |s|
    s.env.wifi = nil
    s.start
    s.run(500)
  end
end
