# frozen_string_literal: true
#
# stackchan_control (config/boards/stackchan/storage/app/tool/), the M5Stack
# StackChan's startup_app: the seven faces of POST /face, what it answers to a
# wrong body, and the line about WiFi. Only that board carries it.

Regress.app "stackchan_control", "config/boards/stackchan/storage/app/tool/stackchan_control.app.rb" do
  on { |t| t.name == "stackchan" }
  # Without the network (test/stackchan/asterism_test.rb is with it).
  setup { |_s| File.delete("/home/asterism/config.toml") }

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

  # /look and /gesture: refused after /servo/off, wrong bodies, then
  # the answers and the turned face of "tilt".
  scene "head" do |s|
    s.start
    bodies = [["/look", '{"yaw_deg":-30,"pitch_deg":50}'], ["/look", "{}"], ["/look", '{"yaw_deg":"3"}'],
              ["/look", '{"pitch_deg":20,"speed":101}'], ["/gesture", '{"gesture":"dance"}'], ["/gesture", "{}"],
              ["/gesture", '{"name":"tilt"}']]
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

  # What POST /led makes of its body, and the two patterns.
  scene "led" do |s|
    s.start
    ask = lambda do |body, ms|
      s.env.extra[:sc_requests] = [[1, "/led", body]]
      s.env.extra[:sc_led] = []
      s.run(ms)
      s.mark("#{body}: #{s.env.extra[:sc_replies].last.inspect} LEDs #{s.env.extra[:sc_led].inspect}")
    end
    ask.call('{"r":40,"g":20,"b":0}', 100)
    ['{"r":40,"g":20}', '{"r":256,"g":0,"b":0}', '{"r":-1,"g":0,"b":0}', '{"r":1.5,"g":0,"b":0}', '{"r":"1","g":0,"b":0}',
     '{"r":1,"g":0,"b":0,"pattern":"strobe"}', '{"off":1}', "{}"].each { |body| ask.call(body, 50) }
    ask.call('{"r":40,"g":20,"b":0,"pattern":"blink"}', 3100)
    ask.call('{"r":4,"g":4,"b":0,"pattern":"breathe"}', 4100)
    ask.call('{"off":true}', 100)
  end

  # The balloon: short, over a face with a mark, long (pages), line ends, and
  # what is refused; then the face alone again.
  scene "say" do |s|
    s.start
    ask = lambda do |path, body, ms|
      s.env.extra[:sc_requests] = [[1, path, body]]
      s.run(ms)
      s.mark("#{path} #{body[0, 60]}: #{s.env.extra[:sc_replies].last.inspect}, #{s.env.extra[:sc_showing]}")
    end
    ask.call("/say", '{"text":"こんにちは","duration_ms":500}', 300)
    ask.call("/face", '{"face":"happy"}', 400)
    long = "吾輩は猫である。名前はまだ無い。どこで生れたかとんと見当がつかぬ。" * 5
    ask.call("/say", %({"text":"#{long}","duration_ms":900}), 300)
    s.run(300)
    ask.call("/say", '{"text":"one two three four five six seven eight nine ten\\n\\nEND😀","duration_ms":99999}', 200)
    ['{"text":""}', '{"text":" \\n "}', '{"text":3}', "{}", '{"text":"a","duration_ms":0}', '{"text":"a","duration_ms":"5"}',
     "{\"text\":\"\xE3\x81\"}", %({"text":"#{"あ" * 201}"})].each { |body| ask.call("/say", body, 50) }
    ask.call("/say", %({"text":"#{"あ" * 200}","duration_ms":100}), 300)
  end

  # A picture: the face waits behind it, a balloon ends it, it ends by itself.
  scene "image" do |s|
    s.env.images["@stackchan/picture"] = [100, 60]
    s.start
    ask = lambda do |path, body, ms|
      s.env.extra[:sc_requests] = [[1, path, body]]
      s.run(ms)
      s.mark("#{path} #{body}: #{s.env.extra[:sc_replies].last.inspect}, #{s.env.extra[:sc_showing]}")
    end
    ask.call("/image", '{"duration_ms":10000}', 200)
    ask.call("/face", '{"face":"sad"}', 200)
    s.env.images["@stackchan/picture"] = [320, 240]
    ask.call("/image", '{"duration_ms":10000}', 100)
    ask.call("/say", '{"text":"絵のあと","duration_ms":10000}', 100)
    ask.call("/image", '{"duration_ms":300}', 500)
    s.env.images["@stackchan/picture"] = nil
    ask.call("/image", '{"duration_ms":300}', 100)
  end

  # What POST /speak, /volume and /beep make of their bodies.
  scene "sound" do |s|
    s.start
    ask = lambda do |path, body|
      s.env.extra[:sc_requests] = [[1, path, body]]
      s.env.extra[:sc_sound] = []
      s.run(50)
      s.mark("#{path} #{body}: #{s.env.extra[:sc_replies].last.inspect} #{s.env.extra[:sc_sound].inspect}")
    end
    s.env.extra[:sc_wav] = 1234
    2.times { ask.call("/speak", "{}") }
    ['{"percent":0}', '{"percent":100}', '{"percent":49.6}', '{"percent":101}', '{"percent":-1}', '{"percent":"30"}',
     '{"percent":true}', "{}", "[]"].each { |body| ask.call("/volume", body) }
    ['{"freq_hz":880,"duration_ms":200}', '{"freq_hz":100,"duration_ms":10}', '{"freq_hz":4000,"duration_ms":2000}',
     '{"freq_hz":99.9,"duration_ms":200}', '{"freq_hz":4001,"duration_ms":200}', '{"freq_hz":880,"duration_ms":9}',
     '{"freq_hz":880,"duration_ms":2001}', '{"freq_hz":880}', '{"duration_ms":200}', '{"freq_hz":"a","duration_ms":200}'
    ].each { |body| ask.call("/beep", body) }
  end

  # The mouth follows the sound, with a balloon, turned, behind a picture, and
  # is the face's own again afterwards.
  scene "mouth" do |s|
    s.start
    talk = lambda do |name|
      [0, 40, 100, 63, 12, nil].each do |open|
        s.env.extra[:sc_mouth] = open
        s.run(100)
      end
      s.mark(name)
    end
    talk.call("neutral")
    s.env.extra[:sc_requests] = [[1, "/face", '{"face":"happy"}']]
    talk.call("happy")
    s.env.extra[:sc_requests] = [[2, "/say", '{"text":"こんにちは","duration_ms":700}']]
    talk.call("with a balloon")
    s.run(200)
    s.env.extra[:sc_head] = true
    s.env.extra[:sc_requests] = [[3, "/gesture", '{"name":"tilt"}']]
    talk.call("turned")
    s.env.images["@stackchan/picture"] = [320, 240]
    s.env.extra[:sc_requests] = [[4, "/image", '{"duration_ms":700}']]
    talk.call("behind a picture")
    s.run(200)
  end

  # The mark of GET /camera and /record: on the face, with a balloon, over a
  # picture (which comes back whole) and when that one ends.
  scene "taking" do |s|
    s.start
    during = lambda do |what, ms = 100|
      s.env.extra[:sc_taking] = what
      s.run(ms)
      s.mark(what || "nothing")
    end
    during.call("camera")
    during.call(nil)
    s.env.extra[:sc_requests] = [[1, "/say", '{"text":"こんにちは","duration_ms":300}']]
    during.call("record")
    during.call(nil, 300)
    s.env.images["@stackchan/picture"] = [320, 240]
    s.env.extra[:sc_requests] = [[2, "/image", '{"duration_ms":300}']]
    during.call(nil)
    during.call("camera")
    during.call(nil)
    during.call("record", 200)
    during.call(nil)
    during.call("record")
    s.env.extra[:sc_requests] = [[3, "/image", '{"duration_ms":300}']]
    s.run(100)
    s.mark("a picture under the mark")
    during.call(nil, 300)
  end

  # A hand on the head: a smile, then the face of the API again.
  scene "touch" do |s|
    s.start
    hand = lambda do |zones, ms|
      s.env.extra[:sc_touch] = zones
      s.run(ms)
      s.mark("#{zones.inspect} #{s.env.extra[:sc_face]}")
    end
    hand.call([0, 0, 0], 100)
    hand.call([0, 2, 0], 100)
    hand.call([1, 0, 0], 100)
    hand.call([0, 0, 0], 1400)
    hand.call([0, 0, 0], 200)
    s.env.extra[:sc_requests] = [[1, "/face", '{"face":"angry"}']]
    hand.call([0, 0, 3], 100)
    hand.call(nil, 1700)
    s.env.extra[:sc_requests] = [[2, "/face", '{"face":"sad"}']]
    s.env.extra[:sc_touch] = [0, 0, 1]
    s.run(50)
    s.env.extra[:sc_requests] = [[3, "/face", '{"face":"sleepy"}']]
    hand.call([0, 0, 0], 100)
  end

  # A finger on the screen for five seconds, and the question it brings.
  scene "setup" do |s|
    s.start
    press = lambda do |what, at, ms|
      s.env.extra[:sc_screen] = at
      s.run(ms)
      s.mark("#{what}: #{s.env.extra[:sc_showing]}, setup #{s.env.extra[:sc_setup].inspect}")
    end
    no = [80, 180]
    yes = [230, 180]
    press.call("held for 4.9 s", [160, 100], 4900)
    press.call("gone", nil, 300)
    press.call("held for 5.2 s, where a button comes", yes, 5200)
    press.call("gone from there", nil, 300)
    s.env.extra[:sc_requests] = [[1, "/say", '{"text":"a"}'], [2, "/face", '{"face":"sad"}']]
    press.call("beside the buttons", [160, 60], 200)
    s.mark(s.env.extra[:sc_replies].last(2).inspect)
    press.call("gone", nil, 300)
    press.call("on one", no, 100)
    press.call("and off it", yes, 100)
    press.call("gone", nil, 300)
    press.call("no", no, 100)
    press.call("gone", nil, 300)
    press.call("held again", no, 5200)
    press.call("nobody answers", nil, 30_000)
    s.env.extra[:sc_no_setup] = true
    press.call("without the setup mode", no, 5200)
    press.call("gone", nil, 300)
    s.env.extra[:sc_no_setup] = false
    s.env.extra[:sc_taking] = "record"
    press.call("during a recording", no, 5200)
    s.env.extra[:sc_taking] = nil
    press.call("after it", no, 200)
    press.call("gone", nil, 300)
    press.call("yes", yes, 100)
    press.call("gone", nil, 200)
  end

  # Ten minutes without a request.
  scene "idle" do |s|
    s.start
    s.env.extra[:sc_requests] = [[1, "/face", '{"face":"angry"}'], [2, "/led", '{"r":0,"g":0,"b":40}']]
    s.run(200)
    s.env.extra[:sc_led] = []
    s.wait(599_000)
    s.run(100)
    s.mark("before: #{s.env.extra[:sc_face]}, LEDs #{s.env.extra[:sc_led].inspect}")
    s.run(1000)
    s.mark("after: #{s.env.extra[:sc_face]}, LEDs #{s.env.extra[:sc_led].inspect}")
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
