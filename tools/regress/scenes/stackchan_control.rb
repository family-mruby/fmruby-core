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

  # /look and /gesture: refused while the servos are off, wrong bodies, then
  # the answers and the turned face of "tilt".
  scene "head" do |s|
    s.start
    bodies = [["/look", '{"yaw_deg":-30,"pitch_deg":50}'], ["/look", "{}"], ["/look", '{"yaw_deg":"3"}'],
              ["/look", '{"pitch_deg":20,"speed":101}'], ["/gesture", '{"gesture":"dance"}'], ["/gesture", "{}"],
              ["/gesture", '{"gesture":"tilt"}']]
    ask = lambda do |path, body, ms|
      s.env.extra[:sc_requests] = [[1, path, body]]
      s.run(ms)
      s.mark("#{path} #{body}: #{s.env.extra[:sc_replies].last.inspect}")
    end
    bodies.each { |path, body| ask.call(path, body, 50) }
    s.env.extra[:sc_head] = true
    ask.call("/look", '{"yaw_deg":-300,"pitch_deg":0}', 50)
    ask.call("/look", '{"pitch_deg":50.5}', 50)
    ask.call("/gesture", '{"gesture":"tilt"}', 300)
    ask.call("/face", '{"face":"angry"}', 300)
    ask.call("/gesture", '{"gesture":"nod"}', 100)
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
