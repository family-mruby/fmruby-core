# frozen_string_literal: true
#
# stackchan_control (config/boards/stackchan/storage/app/tool/), the M5Stack
# StackChan's startup_app: the seven faces of POST /face, what it answers to a
# wrong body, and the line about WiFi. Only that board carries it.

Regress.app "stackchan_control", "config/boards/stackchan/storage/app/tool/stackchan_control.app.rb" do
  on { |t| t.name == "stackchan" }

  scene "faces" do |s|
    s.start
    s.run(200)
    want = %w[happy sad angry sleepy doubt love neutral]
    want.each_with_index do |name, i|
      s.env.extra[:sc_requests] = [[i + 1, "/face", %({"face":"#{name}"})]]
      s.run(150)
      s.mark("#{name}: #{s.env.extra[:sc_replies].last.inspect}, /status says #{s.env.extra[:sc_face]}")
    end
  end

  # Breathing and a blink.
  scene "alive" do |s|
    s.start
    s.run(7000)
  end

  scene "refusals" do |s|
    s.start
    ['{"face":"laugh"}', '{"face":3}', "{}", "[]", "", '{"face":', "3"].each_with_index do |body, i|
      s.env.extra[:sc_requests] = [[i + 1, "/face", body]]
      s.run(50)
      s.mark("#{body.inspect}: #{s.env.extra[:sc_replies].last.inspect}")
    end
  end

  scene "wifi" do |s|
    s.env.wifi = nil
    s.start
    s.run(100)
    s.env.wifi = { connected: false, ssid: "fmrb-net", ip: "0.0.0.0", hostname: "fmruby-a1b2c3" }
    s.run(1100)
    s.env.wifi = { connected: true, ssid: "fmrb-net", ip: "192.0.2.10", hostname: "fmruby-a1b2c3" }
    s.run(1100)
  end
end
