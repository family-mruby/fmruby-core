# frozen_string_literal: true
#
# The face app of the StackChan (config/boards/stackchan/storage/app/tool/
# stackchan_control.app.rb) on the Asterism network, without the board and the
# network: the app, FmrbAsterism::Link and the app framework as they ship, on
# the stand-ins of tools/regress (the network is its fake_asterism.rb).
#
#   ruby test/stackchan/asterism_test.rb        (rake stackchan:test runs it)
#
# Every test is a scene in a process of its own; a failed check ends it.
require "fileutils"
require_relative "../../tools/regress/run"

module SCAsterism
  CONF = "/home/asterism/config.toml"

  class Failed < StandardError; end

  module_function

  def eq(want, got, what)
    raise Failed, "#{what}: expected #{want.inspect}, got #{got.inspect}" unless want == got
  end

  # One request over HTTP and what the app answered: [status, Hash].
  def http(s, path, body)
    s.env.extra[:sc_replies] = []
    s.env.extra[:sc_requests] = [[1, path, body]]
    s.run(50)
    reply = s.env.extra[:sc_replies].last or raise Failed, "no answer to #{path}"
    [reply[1], JSON.parse(reply[2])]
  end

  # A call as Asterism makes it: the value, or [class, message] of what it raised.
  def call(s, name, *args, **kw)
    s.net.exposed.fetch("robot").public_send(name, *args, **kw)
  rescue StandardError => e
    [e.class, e.message]
  end

  def connects(s) = s.net.calls.count { |c| c[0] == :connect }

  def touches(s) = s.net.published.map { |key, v| [key.split("/").last(2).join("/"), v["type"], v["zone"]] }

  def hand(s, zones, ms = 100)
    s.env.extra[:sc_touch] = zones
    s.run(ms)
  end

  # Connected to the network, the WiFi there.
  def up(s)
    s.env.wifi = { connected: true, ssid: "fmrb-net", ip: "192.0.2.10", hostname: "fmruby-a1b2c3" }
    s.start
    s.run(200)
    eq(true, s.net.connected, "connected")
  end
end

T = SCAsterism

Regress.app "stackchan_asterism", "config/boards/stackchan/storage/app/tool/stackchan_control.app.rb" do
  on { |t| t.name == "stackchan" }

  scene "without config.toml nothing of Asterism is touched" do |s|
    File.delete(T::CONF)
    # Naming it is what sets the gem up on the board.
    Object.send(:remove_const, :FmrbAsterism)
    Object.send(:remove_const, :Asterism)
    s.env.wifi = { connected: true, ssid: "fmrb-net", ip: "192.0.2.10", hostname: "fmruby-a1b2c3" }
    s.start
    T.hand(s, [0, 2, 0])
    T.hand(s, [0, 0, 0], 40_000)
    T.eq([200, { "ok" => true, "face" => "sad" }], T.http(s, "/face", '{"face":"sad"}'), "/face")
    T.eq([], s.net.calls, "calls")
    s.app.on_destroy
  end

  scene "with it the object is there, and it says what HTTP says" do |s|
    T.up(s)
    T.eq(1, T.connects(s), "connects")
    s.env.extra[:sc_head] = true
    [["/face", '{"face":"happy"}', [:face, "happy"], {}],
     ["/look", '{"yaw_deg":-30,"pitch_deg":50}', [:look, -30, 50], {}],
     ["/look", '{"yaw_deg":-300,"pitch_deg":0,"speed":20}', [:look, -300, 0, 20], {}],
     ["/look", '{"pitch_deg":50.5}', [:look, nil, 50.5], {}],
     ["/gesture", '{"name":"nod"}', [:gesture, "nod"], {}],
     ["/led", '{"r":40,"g":20,"b":0}', [:led, 40, 20, 0], {}],
     ["/led", '{"r":40,"g":20,"b":0,"pattern":"blink"}', [:led, 40, 20, 0, "blink"], {}],
     ["/led", '{"off":true}', [:led], { off: true }],
     ["/say", '{"text":"hello"}', [:say, "hello"], {}],
     ["/say", '{"text":"hello","duration_ms":99999}', [:say, "hello", 99_999], {}],
     ["/volume", '{"percent":40}', [:volume, 40], {}],
     ["/beep", '{"freq_hz":880,"duration_ms":200}', [:beep, 880, 200], {}]].each do |path, body, args, kw|
      status, want = T.http(s, path, body)
      T.eq(200, status, "#{path} #{body}")
      want.delete("ok")
      T.eq(want, T.call(s, *args, **kw), args.inspect)
    end
    T.eq({ "battery_percent" => 80, "face" => "happy", "volume" => 30 }, T.call(s, :status), "status")
  end

  scene "what HTTP refuses is raised with the same words" do |s|
    T.up(s)
    s.env.extra[:sc_head] = true
    [["/face", '{"face":"laugh"}', [:face, "laugh"]],
     ["/look", "{}", [:look]],
     ["/look", '{"yaw_deg":"3"}', [:look, "3"]],
     ["/look", '{"pitch_deg":20,"speed":101}', [:look, nil, 20, 101]],
     ["/gesture", '{"name":"dance"}', [:gesture, "dance"]],
     ["/led", '{"r":256,"g":0,"b":0}', [:led, 256, 0, 0]],
     ["/led", '{"r":1,"g":0,"b":0,"pattern":"x"}', [:led, 1, 0, 0, "x"]],
     ["/say", '{"text":""}', [:say, ""]],
     ["/say", '{"text":"a","duration_ms":0}', [:say, "a", 0]],
     ["/volume", '{"percent":101}', [:volume, 101]],
     ["/beep", '{"freq_hz":99,"duration_ms":200}', [:beep, 99, 200]],
     ["/beep", '{"freq_hz":880,"duration_ms":2001}', [:beep, 880, 2001]]].each do |path, body, args|
      status, said = T.http(s, path, body)
      T.eq(400, status, "#{path} #{body}")
      T.eq([ArgumentError, said["error"]], T.call(s, *args), args.inspect)
    end
    # After /servo/off: a 409.
    s.env.extra[:sc_head] = nil
    [["/look", '{"yaw_deg":3}', [:look, 3]], ["/gesture", '{"name":"nod"}', [:gesture, "nod"]]].each do |path, body, args|
      status, said = T.http(s, path, body)
      T.eq(409, status, path)
      T.eq([RuntimeError, said["error"]], T.call(s, *args), args.inspect)
    end
    # HTTP's own server refuses this one before the app sees it.
    s.env.extra[:sc_taking] = "record"
    s.run(100)
    s.env.extra[:sc_sound] = []
    T.eq([RuntimeError, "a recording is being made"], T.call(s, :beep, 880, 200), "beep")
    T.eq([], s.env.extra[:sc_sound], "sounds")
  end

  scene "a hand on the head: when it comes and when it goes" do |s|
    T.up(s)
    T.hand(s, [0, 0, 0])
    T.eq([], T.touches(s), "nothing yet")
    T.hand(s, [2, 0, 0], 500)
    T.hand(s, [1, 2, 0], 500)
    T.hand(s, [0, 0, 3], 500)
    T.eq([["stackchan/touch", "touch", "front"]], T.touches(s), "one start")
    T.hand(s, [0, 0, 0], 500)
    T.eq([["stackchan/touch", "touch", "front"], ["stackchan/touch", "release", "back"]], T.touches(s), "one end")
    at = s.net.published.map { |_k, v| v["uptime_ms"] }
    T.eq(true, (1400..1600).cover?(at[1] - at[0]), "the time between (#{at[1] - at[0]} ms)")
    T.hand(s, [0, 1, 0])
    T.hand(s, nil)   # the sensor does not answer
    T.eq(%w[touch release touch release], T.touches(s).map { |t| t[1] }, "again")
  end

  scene "ten minutes without a call" do |s|
    T.up(s)
    T.call(s, :face, "angry")
    s.wait(599_000)
    s.run(100)
    T.eq("angry", s.env.extra[:sc_face], "before")
    T.call(s, :volume, 20)
    s.wait(599_000)
    T.call(s, :status)
    s.run(100)
    T.eq("angry", s.env.extra[:sc_face], "a call puts it off")
    s.run(1100)
    T.eq("neutral", s.env.extra[:sc_face], "status does not")
  end

  scene "HTTP answers while the router is away and after it is back" do |s|
    T.up(s)
    s.net.refuse = "no route"
    s.net.down!
    s.run(100)
    T.eq(false, s.net.connected, "closed")
    T.eq([200, { "ok" => true, "face" => "sad" }], T.http(s, "/face", '{"face":"sad"}'), "/face")
    T.hand(s, [0, 2, 0], 60_000)
    T.hand(s, [0, 0, 0])
    T.eq([], T.touches(s), "touches")
    T.eq(true, (2..3).cover?(T.connects(s)), "tries in a minute (#{T.connects(s)})")
    T.eq([200, { "ok" => true, "face" => "love" }], T.http(s, "/face", '{"face":"love"}'), "/face between tries")
    s.net.refuse = nil
    s.net.exposed.clear
    s.run(31_000)
    T.eq({ "face" => "happy" }, T.call(s, :face, "happy"), "a call after the return")
    T.hand(s, [0, 2, 0])
    T.eq([["stackchan/touch", "touch", "middle"]], T.touches(s), "a touch after the return")
  end

  scene "no try without WiFi, and a lost WiFi closes the connection" do |s|
    s.env.wifi = { connected: false, ssid: "fmrb-net", ip: "0.0.0.0", hostname: "fmruby-a1b2c3" }
    s.start
    s.run(60_000)
    T.eq(0, T.connects(s), "connects")
    s.env.wifi = s.env.wifi.merge(connected: true)
    s.run(200)
    T.eq(1, T.connects(s), "connects with WiFi")
    s.env.wifi = s.env.wifi.merge(connected: false)
    s.run(1200)
    T.eq(false, s.net.connected, "connected")
    s.run(60_000)
    T.eq(1, T.connects(s), "connects without WiFi")
    T.eq(200, T.http(s, "/face", '{"face":"sad"}')[0], "/face")
  end

  scene "the end of the app closes the connection" do |s|
    T.up(s)
    s.app.on_destroy
    T.eq(false, s.net.connected, "connected")
  end
end

jobs = Regress.jobs(nil)
abort "no profile with the StackChan" if jobs.empty?
failed = 0
dir = File.join(Regress::CORE, "test/stackchan/build")
FileUtils.mkdir_p(dir)
jobs.each do |job|
  pid = fork do
    $stdout = File.new(File::NULL, "w")
    Regress.run_child(job, Regress.tracked, File.join(dir, "asterism.txt"))
    exit!(0)
  rescue Exception => e # rubocop:disable Lint/RescueException
    warn "#{e.class}: #{e.message}", *(e.is_a?(T::Failed) ? [] : e.backtrace.first(6))
    exit!(1)
  end
  Process.wait(pid)
  ok = $?.success?
  failed += 1 unless ok
  puts "#{ok ? 'ok  ' : 'FAIL'} #{job.scene.name}"
end
puts "stackchan asterism: #{jobs.size} tests, #{failed} failed"
exit(failed.zero? ? 0 : 1)
