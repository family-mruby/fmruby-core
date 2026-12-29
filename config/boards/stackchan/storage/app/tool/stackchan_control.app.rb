# The StackChan's face, and what answers its HTTP API (doc/stackchan/plan.md
# 4.3): the M5Stack StackChan's startup_app.
#
# Face design derived from M5Stack StackChan (https://github.com/m5stack/StackChan),
# MIT License, Copyright (c) 2026 M5Stack Technology CO LTD. No StackChan source
# code or image assets are included; the geometry/animation is reimplemented in
# Ruby. The license: LICENSE-StackChan.txt next to this file.
#
# The face is family-mruby-apps' apps/stackchan (its parameters come from
# there), with these differences:
#   - the seven faces of the API: neutral happy sad angry sleepy doubt love
#   - no window frame, no mouse, no presets
#   - it blinks and breathes; the mouth moves to a sound (POST /speak, /beep)
#   - touched on the head it smiles for a moment
#   - while a balloon is there it is higher up and breathes less
#   - only a part whose shape or place changed is drawn again
#
# The address is small in the bottom left corner; without WiFi a line there
# says so instead.
#
# On the screen is the face, the face with a balloon (POST /say) or a picture
# (POST /image). The latter two end by themselves; each replaces the other.
# Ten minutes without a request: the neutral face, no balloon, the LEDs off.
#
# While GET /camera or GET /record goes on, a mark in the top left corner says
# so, whatever else is there (nothing is taken without it, stackchan_take.c).
#
# A finger on the screen for five seconds: it asks whether to restart into the
# setup mode, where the WiFi settings are written over Bluetooth. The question
# goes away by itself after half a minute.
#
# The requests come through the module StackChan (picoruby-fmrb-stackchan). To
# answer another path, add it to #answer (and to s_routes in main/drivers/
# stackchan/stackchan_api.c).
#
# With /home/asterism/config.toml the same is on the Asterism network, as the
# object <node>/stackchan/robot (StackChanRobot below), and a hand on the head
# goes out on the topic <node>/stackchan/touch. Pictures and sounds stay with
# HTTP. Without that file nothing of Asterism is set up.

# What other machines call. Every method is the HTTP path of its name with the
# values in this order: the same checks, answers and clamps (#asked). What HTTP
# refuses with a 400 is an ArgumentError here, a 409 or 503 a RuntimeError.
class StackChanRobot
  def self.methods_told
    {
      face: { args: ["name"], doc: "neutral happy sad angry sleepy doubt love" },
      look: { args: ["yaw", "pitch", "speed"], arity: -1,
              doc: "Turn the head: degrees, yaw plus is its own right (-90 to 90), pitch 10 to 80, speed 0 to 100 (50). nil: that axis stays." },
      gesture: { args: ["name"], doc: "nod shake tilt home" },
      led: { args: ["r", "g", "b", "pattern"], arity: -1,
             doc: "The 12 LEDs, 0 to 255 each; pattern blink or breathe. led(off: true) turns them off." },
      say: { args: ["text", "duration_ms"], arity: -1, doc: "A balloon of up to 200 characters for 5000 ms, 30000 at most." },
      volume: { args: ["percent"], doc: "0 to 100" },
      beep: { args: ["freq_hz", "duration_ms"], doc: "100 to 4000 Hz, 10 to 2000 ms" },
      status: { args: [], doc: "Battery, angles, face, volume and what is shown" }
    }
  end

  def initialize(app)
    @app = app
  end

  def face(name)
    @app.asked("/face", { "face" => name })
  end

  def look(yaw = nil, pitch = nil, speed = nil)
    @app.asked("/look", { "yaw_deg" => yaw, "pitch_deg" => pitch, "speed" => speed })
  end

  def gesture(name)
    @app.asked("/gesture", { "name" => name })
  end

  def led(r = nil, g = nil, b = nil, pattern = nil, off: nil)
    @app.asked("/led", { "r" => r, "g" => g, "b" => b, "pattern" => pattern, "off" => off })
  end

  def say(text, duration_ms = nil)
    @app.asked("/say", { "text" => text, "duration_ms" => duration_ms })
  end

  def volume(percent)
    @app.asked("/volume", { "percent" => percent })
  end

  def beep(freq_hz, duration_ms)
    @app.asked("/beep", { "freq_hz" => freq_hz, "duration_ms" => duration_ms })
  end

  # GET /status without what is about the network. As there, asking does not
  # put off IDLE_MS.
  def status
    st = JSON.parse(StackChan.status)
    st.delete("ok")
    st.delete("wifi_rssi")
    st
  end
end

class StackChanControlApp < FmrbApp
  TICK_MS = 50
  WIFI_POLL_MS = 1000
  IDLE_MS = 600_000

  DESIGN_W = 320              # the screen the center-origin numbers assume
  DESIGN_H = 240

  BREATH_CYCLE_MS = 6600
  BREATH_AMP = 16
  BLINK_MS = 90               # each way
  BLINK_WEIGHT = 25           # not fully shut

  EYE_R = 10
  EYE_DX = 70
  EYE_DY = -16
  MOUTH_DY = 26

  COL_BG = 0x00
  COL_FACE = 0xFF
  COL_ORANGE = 0xF5
  COL_RED = 0xE0
  COL_DIM = 0x92
  COL_WAIT = 0xF4

  # name => [eye weight 0..100, eyelid rotation in 0.1 degrees (mirrored on
  # the right), mouth open 0..100, mark]
  FACES = {
    "neutral" => [100, 0, 10, nil],
    "happy" => [72, 1550, 70, nil],
    "sad" => [70, -400, 10, nil],
    "angry" => [70, 450, 25, :angry],
    "sleepy" => [35, -50, 5, nil],
    "doubt" => [75, 0, 15, nil],
    "love" => [72, 1550, 70, :heart]
  }

  SMILE = [72, 1550, 40, nil]
  SMILE_MS = 1500             # after the hand has gone

  # name => [yaw, pitch, milliseconds] one after the other; nil stays
  GESTURES = {
    "nod" => [[nil, 22, 250], [nil, 10, 250], [nil, 22, 250], [nil, 10, 250]],
    "shake" => [[-15, nil, 250], [15, nil, 250], [-15, nil, 250], [0, nil, 250]],
    "tilt" => [[10, 20, 500]],
    "home" => [[0, 10, 1000]]
  }
  TILT_DEG = 10               # the face's, with the gesture of that name

  LED_PATTERNS = ["blink", "breathe"]
  BLINK_HALF_MS = 1000        # on, and off: no faster than this
  BREATHE_MS = 4000           # there and back

  MOUTH_SHUT = 5              # while a sound plays the mouth is from here
  MOUTH_WIDE = 85             # to here, in steps of
  MOUTH_STEP = 10

  TAKING = {                  # the mark: [text, colour of its dot]
    "camera" => ["CAMERA", 0xFF],
    "record" => ["REC", 0xE0]
  }
  TAKING_BOX = [0, 0, 64, 20]

  SAY_MS = 5000
  SAY_MS_MAX = 30_000
  SAY_CHARS = 200
  SAY_LIFT = 38               # how much higher the face is then
  SAY_Y = 148                 # the balloon's top; its tail is above
  SAY_TAIL = 8
  SAY_COLS = 36               # half-width characters in a line
  SAY_LINES = 4               # in a page
  SAY_LINE_H = 19
  SAY_PAD_X = 12
  SAY_PAD_Y = 6
  HOLD_MS = 5000              # a finger on the screen, until it asks
  LIFT_MS = 150               # a finger not seen for this long has gone
  ASK_MS = 30_000
  ASK_BUTTONS = [             # [what, text, x, colour]
    [:cancel, "やめる", 20, 0x92],
    [:restart, "再起動", 170, 0xFF]
  ]
  ASK_BUTTON_Y = 156
  ASK_BUTTON_W = 130
  ASK_BUTTON_H = 60
  ASTERISM_CONF = "/home/asterism/config.toml"
  ASTERISM_RETRY_MS = 30_000  # a try holds the face up, for up to 1.5 s
  FOREVER_MS = 0x3FFFFFFF
  ZONES = ["front", "middle", "back"]   # as GET /events names them

  NO_LINE_START = "、。，．・」』）】〉》！？ーぁぃぅぇぉっゃゅょァィゥェォッャュョ,.!?)"

  def on_create
    layout(@user_area_width, @user_area_height)
    @blink = :open
    @blink_at = Machine.board_millis + 2000 + rand(4000)
    @wifi_at = nil
    @net_key = nil
    @tilt = 0
    @lift = 0
    @led = [0, 0, 0]
    @led_pattern = nil
    @led_at = 0
    @smile_until = nil        # smiling until then
    @taking = nil
    @picture = nil            # [image, x, y] of POST /image while it is shown
    @asked_at = Machine.board_millis
    @busy = false             # something to put back after IDLE_MS
    JSON.parse("{}")          # set the parser up now, not in the first request
    StackChan.serve
    set_face("neutral")
    show("face")
    redraw
    Log.info("stackchan_control: #{@w}x#{@h}")
    @hand = nil               # the zone it is on, while one is there
    @touch_topic = nil
    @down_at = nil            # since when a finger is on the screen
    @link = nil
    return unless File.exist?(ASTERISM_CONF)
    @link_at = 0
    # Without WiFi it does not try.
    @link = FmrbAsterism::Link.new(self, "stackchan", tag: "stackchan_control", retry_ms: ASTERISM_RETRY_MS,
                                   wifi_wait_ms: FOREVER_MS)
  end

  def on_destroy
    @link.close if @link
  end

  # The Link: connected, and not any more.
  def link_up(link)
    link.conn.expose("robot", StackChanRobot.new(self), methods: StackChanRobot.methods_told,
                     doc: "The StackChan: face, head, LEDs, balloon, beep.")
    @touch_topic = link.conn.publish("touch", type: :state, desc: "A hand on the head: type touch when it comes, " \
                                                                  "release when it goes; zone front, middle or back")
  end

  def link_down(_link)
    @touch_topic = nil
  end

  # A method of StackChanRobot: what the HTTP path answers to msg, as a Hash.
  def asked(path, msg)
    asked_now
    # The HTTP server refuses this one before the app gets it.
    raise "a recording is being made" if path == "/beep" && StackChan.taking == "record"
    status, json = act(path, msg)
    said = JSON.parse(json)
    raise ArgumentError, said["error"] if status == 400
    raise said["error"] unless status == 200
    said.delete("ok")
    said
  end

  def on_resize(new_width, new_height)
    layout(new_width, new_height)
    end_show
    redraw
  end

  def on_update
    t0 = Machine.board_millis
    StackChan.beat
    handle_request
    keep_link(t0) if @link
    rest_face if @busy && t0 - @asked_at >= IDLE_MS && @showing != "setup"
    show_led(t0)
    feel(t0)
    feel_screen(t0)
    show_taking
    if @showing != "face"
      end_show if t0 - @shown_at >= @show_ms
      turn_page(t0) if @showing == "say"
    end
    if @showing == "face" || @showing == "say"
      draw_net if @showing == "face" && (@wifi_at.nil? || t0 - @wifi_at >= WIFI_POLL_MS)
      draw_face(t0)
    end
    if @dirty
      @gfx.present
      @dirty = false
    end
    rest = TICK_MS - (Machine.board_millis - t0)
    rest < 1 ? 1 : rest
  end

  private

  # --- the API ---------------------------------------------------------------

  def handle_request
    id, path, body = StackChan.request
    return unless id
    asked_now
    begin
      status, json = answer(path, body)
    rescue => e
      Log.error("stackchan_control: #{path}: #{e.class} #{e.message}")
      status = 500
      json = failure("the app failed")
    end
    StackChan.reply(id, status, json)
  end

  # Somebody is there: IDLE_MS begins again.
  def asked_now
    @asked_at = Machine.board_millis
    @busy = true
  end

  # [HTTP status, JSON] for one request.
  def answer(path, body)
    msg = parse(body)
    return [400, failure("the body is not a JSON object")] unless msg
    act(path, msg)
  end

  # Of one over Asterism too (#asked).
  def act(path, msg)
    if @showing == "setup" && (path == "/say" || path == "/image")
      return [409, failure("the screen is asking about the setup mode")]
    end
    case path
    when "/face" then post_face(msg)
    when "/look" then post_look(msg)
    when "/gesture" then post_gesture(msg)
    when "/led" then post_led(msg)
    when "/say" then post_say(msg)
    when "/image" then show_image(msg["duration_ms"])
    when "/speak" then post_speak
    when "/volume" then post_volume(msg)
    when "/beep" then post_beep(msg)
    else [404, failure("no such path")]
    end
  end

  def parse(body)
    msg = JSON.parse(body)
    msg.is_a?(Hash) ? msg : nil
  rescue StandardError
    nil
  end

  def failure(text)
    "{\"ok\":false,\"error\":\"#{text}\"}"
  end

  def post_face(msg)
    name = msg["face"]
    return [400, failure("face is missing")] unless name.is_a?(String)
    return [400, failure("unknown face")] unless FACES[name]
    set_face(name)
    [200, "{\"ok\":true,\"face\":\"#{name}\"}"]
  end

  def post_look(msg)
    yaw = msg["yaw_deg"]
    pitch = msg["pitch_deg"]
    speed = msg["speed"]
    return [400, failure("yaw_deg or pitch_deg is missing")] if yaw.nil? && pitch.nil?
    [yaw, pitch, speed].each do |v|
      return [400, failure("a number is needed")] unless v.nil? || v.is_a?(Integer) || v.is_a?(Float)
    end
    speed = 50 if speed.nil?
    return [400, failure("speed is 0 to 100")] unless speed >= 0 && speed <= 100
    head do
      to = StackChan.look(yaw: yaw, pitch: pitch, speed: speed.to_i)
      @tilt = 0
      "\"yaw_deg\":#{to[0] || "null"},\"pitch_deg\":#{to[1] || "null"}"
    end
  end

  def post_gesture(msg)
    name = msg["name"] || msg["gesture"]
    return [400, failure("name is missing")] unless name.is_a?(String)
    return [400, failure("unknown gesture")] unless GESTURES[name]
    head do
      StackChan.play(GESTURES[name])
      @tilt = name == "tilt" ? TILT_DEG : 0
      "\"gesture\":\"#{name}\""
    end
  end

  # What the block returns goes into the answer; the head may refuse.
  def head
    [200, "{\"ok\":true,#{yield}}"]
  rescue ArgumentError => e
    [400, failure(e.message)]
  rescue RuntimeError => e
    [409, failure(e.message)]
  end

  def post_led(msg)
    off = msg["off"]
    return [400, failure("off is true or false")] unless off.nil? || off == true || off == false
    pattern = nil
    color = [0, 0, 0]
    unless off
      pattern = msg["pattern"]
      return [400, failure("unknown pattern")] unless pattern.nil? || LED_PATTERNS.include?(pattern)
      color = [msg["r"], msg["g"], msg["b"]]
      color.each do |v|
        return [400, failure("r, g and b are 0 to 255")] unless v.is_a?(Integer) && v >= 0 && v <= 255
      end
    end
    set_led(color, pattern)
    [200, "{\"ok\":true,\"r\":#{color[0]},\"g\":#{color[1]},\"b\":#{color[2]}," \
          "\"pattern\":#{pattern ? "\"#{pattern}\"" : "null"}}"]
  end

  def post_say(msg)
    text = msg["text"]
    ms = msg["duration_ms"]
    ms = SAY_MS if ms.nil?
    return [400, failure("text is missing")] unless text.is_a?(String)
    return [400, failure("duration_ms is a number above 0")] unless (ms.is_a?(Integer) || ms.is_a?(Float)) && ms > 0
    fit = StackChan.text(text)
    return [400, failure("text is not UTF-8")] unless fit
    return [400, failure("text is longer than #{SAY_CHARS} characters")] if text.length > SAY_CHARS
    return [400, failure("text is empty")] if fit.strip.empty?
    ms = ms > SAY_MS_MAX ? SAY_MS_MAX : ms.to_i
    ms = 1 if ms < 1
    say(fit.strip, ms)
    [200, "{\"ok\":true,\"duration_ms\":#{ms},\"pages\":#{@pages.length}}"]
  end

  # The WAV itself is with the firmware (stackchan_sound.c).
  def post_speak
    ms = StackChan.speak
    return [503, failure("the sound cannot be played")] unless ms
    [200, "{\"ok\":true,\"duration_ms\":#{ms}}"]
  end

  def post_volume(msg)
    percent = whole(msg["percent"], 0, 100)
    return [400, failure("percent is 0 to 100")] unless percent
    StackChan.volume = percent
    [200, "{\"ok\":true,\"volume\":#{percent}}"]
  end

  def post_beep(msg)
    hz = whole(msg["freq_hz"], 100, 4000)
    return [400, failure("freq_hz is 100 to 4000")] unless hz
    ms = whole(msg["duration_ms"], 10, 2000)
    return [400, failure("duration_ms is 10 to 2000")] unless ms
    return [503, failure("the sound cannot be played")] unless StackChan.beep(hz, ms)
    [200, "{\"ok\":true,\"freq_hz\":#{hz},\"duration_ms\":#{ms}}"]
  end

  # A number from min to max as an Integer, nil for anything else.
  def whole(v, min, max)
    return nil unless v.is_a?(Integer) || v.is_a?(Float)
    v >= min && v <= max ? v.round : nil
  end

  # --- Asterism --------------------------------------------------------------

  # One step of the connection. Nothing is sent once WiFi is gone: a send
  # would wait. (Zenoh on this board does not open a lost session again by
  # itself: lib/upstream/family_mruby_esp32.rb. The Link does.)
  def keep_link(now)
    if now - @link_at >= WIFI_POLL_MS && @link.connected?
      @link_at = now
      info = FmrbApp.wifi_info
      return @link.lost("WiFi is gone") if info && !info[:connected]
    end
    @link.update
  end

  # A hand comes and goes: the first zone it is on, the last one it was on, and
  # nothing in between.
  def tell_touch(now, zone)
    if zone && @hand.nil?
      put_touch("touch", zone, now)
    elsif zone.nil? && @hand
      put_touch("release", @hand, now)
    end
    @hand = zone
  end

  def put_touch(type, zone, now)
    return unless @touch_topic
    @touch_topic.put({ "type" => type, "zone" => ZONES[zone], "uptime_ms" => now })
  rescue Asterism::Error => e
    Log.warn("stackchan_control: touch: #{e.message}")
  end

  # --- what is shown ---------------------------------------------------------

  # Nobody has asked for anything for a while. The head stays as it is.
  def rest_face
    Log.info("stackchan_control: idle")
    @busy = false
    end_show
    @tilt = 0
    set_face("neutral")
    set_led([0, 0, 0], nil)
  end

  def set_led(color, pattern)
    @led = color
    @led_pattern = pattern
    @led_at = Machine.board_millis
  end

  # The colour of this moment; StackChan.led writes it when it is a new one.
  def show_led(now)
    level = 100
    t = now - @led_at
    if @led_pattern == "blink"
      level = 0 if t / BLINK_HALF_MS % 2 == 1
    elsif @led_pattern == "breathe"
      half = BREATHE_MS / 2
      t %= BREATHE_MS
      level = (t < half ? t : BREATHE_MS - t) * 100 / half
    end
    StackChan.led(@led[0] * level / 100, @led[1] * level / 100, @led[2] * level / 100)
  end

  # A hand on the head: a smile that leaves the face of the API as it is.
  def feel(now)
    zones = StackChan.touch
    zone = nil
    if zones
      zone = 2 if zones[2] > 0
      zone = 1 if zones[1] > 0
      zone = 0 if zones[0] > 0
    end
    tell_touch(now, zone) if @link
    if zone
      wear(SMILE) unless @smile_until
      @smile_until = now + SMILE_MS
    elsif @smile_until && now >= @smile_until
      set_face(@face)
    end
  end

  # A finger on the screen: held, it brings the question; while that is there, a
  # button counts when the finger comes down and goes up on it.
  def feel_screen(now)
    at = StackChan.screen
    if at
      on = @showing == "setup" ? ask_button(at) : nil
      unless @down_at
        @down_at = now
        @down_on = on
      end
      @seen_at = now
      @seen_on = on
      ask_setup if now - @down_at >= HOLD_MS && @showing != "setup" && @taking.nil? && StackChan.setup?
    elsif @down_at && now - @seen_at >= LIFT_MS
      @down_at = nil
      answer_setup(@down_on) if @showing == "setup" && @down_on && @down_on == @seen_on
    end
  end

  def ask_button(at)
    ASK_BUTTONS.each do |b|
      return b[0] if at[0] >= px(b[2]) && at[0] < px(b[2] + ASK_BUTTON_W) &&
                     at[1] >= px(ASK_BUTTON_Y) && at[1] < px(ASK_BUTTON_Y + ASK_BUTTON_H)
    end
    nil
  end

  def ask_setup
    end_show
    @down_on = nil            # this finger has to go first
    show("setup", ASK_MS)
    @gfx.fill_rect(0, 0, @w, @h, COL_BG)
    @gfx.set_font(:ja, 16)
    ask_line(44, "設定モードで再起動しますか", COL_FACE)
    ask_line(84, "Bluetooth で WiFi などを設定できます", COL_DIM)
    ask_line(104, "その間、顔と HTTP は動きません", COL_DIM)
    ASK_BUTTONS.each do |_what, text, x, color|
      @gfx.fill_round_rect(px(x), px(ASK_BUTTON_Y), px(ASK_BUTTON_W), px(ASK_BUTTON_H), 8, color)
      @gfx.draw_text(px(x) + (px(ASK_BUTTON_W) - @gfx.text_width(text)) / 2,
                     px(ASK_BUTTON_Y) + (px(ASK_BUTTON_H) - 16) / 2, text, COL_BG)
    end
    @dirty = true
  end

  def ask_line(y, text, color)
    @gfx.draw_text((@w - @gfx.text_width(text)) / 2, px(y), text, color)
  end

  def answer_setup(what)
    return end_show if what == :cancel
    @gfx.fill_rect(0, 0, @w, @h, COL_BG)
    ask_line(112, "再起動しています", COL_FACE)
    @gfx.present
    @link.close if @link
    StackChan.setup
  end

  def show_taking
    what = StackChan.taking
    return if what == @taking
    @taking = what
    if what
      draw_taking
    elsif @picture
      draw_picture
    else
      erase(TAKING_BOX)
    end
    @dirty = true
  end

  def draw_taking
    text, color = TAKING[@taking]
    erase(TAKING_BOX)
    @gfx.fill_circle(10, 10, 5, color)
    @gfx.set_font(:default)
    @gfx.draw_text(20, 6, text, COL_FACE)
  end

  def show(name, ms = 0)
    @showing = name
    @shown_at = Machine.board_millis
    @show_ms = ms
    StackChan.showing = name
  end

  # Back to the face alone.
  def end_show
    if @showing == "setup"
      show("face")
      redraw
    elsif @showing == "image"
      drop_picture
      show("face")
      redraw
    elsif @showing == "say"
      show("face")
      @lift = 0
      erase(@balloon)
      @net_key = nil
      draw_net
      @dirty = true
    end
  end

  def say(text, ms)
    @lift = px(SAY_LIFT)
    end_show
    # The face goes up first: it erases where it was.
    @lift = px(SAY_LIFT)
    draw_face(Machine.board_millis)
    lines = wrap(text)
    @pages = []
    @pages << lines.shift(SAY_LINES) until lines.empty?
    @page = 0
    show("say", ms)
    draw_balloon
  end

  def turn_page(now)
    page = (now - @shown_at) * @pages.length / @show_ms
    return if page == @page || page >= @pages.length
    @page = page
    draw_page
  end

  # Lines of SAY_COLS half-width characters: not inside a word of ASCII when it
  # fits a line, and no line begins with a mark that ends one.
  def wrap(text)
    lines = []
    text.split("\n").each do |para|
      line = ""
      cols = 0
      para.rstrip.each_char do |c|
        n = c.bytesize == 1 ? 1 : 2
        if cols + n > SAY_COLS && c == " "
          lines << line
          line = ""
          cols = 0
          next
        elsif cols + n > SAY_COLS
          at = break_at(line, c)
          lines << line[0, at].rstrip
          line = line[at, line.length - at]
          cols = 0
          line.each_char { |d| cols += d.bytesize == 1 ? 1 : 2 }
        end
        line << c
        cols += n
      end
      lines << line
    end
    lines
  end

  # How many characters of a full line stay in it when c comes next.
  def break_at(line, c)
    n = line.length
    if c.bytesize == 1
      k = n
      k -= 1 while k > 0 && line[k - 1].bytesize == 1 && line[k - 1] != " "
      return k if k > 0
    end
    NO_LINE_START.include?(c) && n > 1 ? n - 1 : n
  end

  # As large as its largest page.
  def draw_balloon
    @gfx.set_font(:ja, 16)
    w = 0
    rows = 0
    @pages.each do |lines|
      rows = lines.length if lines.length > rows
      lines.each do |line|
        n = @gfx.text_width(line)
        w = n if n > w
      end
    end
    w += SAY_PAD_X * 2
    w = @w - 4 if w > @w - 4
    w = 48 if w < 48
    h = rows * SAY_LINE_H + SAY_PAD_Y * 2
    x = (@w - w) / 2
    y = px(SAY_Y)
    @balloon = [x, y - SAY_TAIL, w, h + SAY_TAIL]
    @gfx.fill_rect(0, @h - 20, @w, 20, COL_BG) if y + h > @h - 20
    @gfx.fill_round_rect(x, y, w, h, 8, COL_FACE)
    @gfx.fill_triangle(@cx - 8, y, @cx + 8, y, @cx, y - SAY_TAIL, COL_FACE)
    draw_page
  end

  def draw_page
    x = @balloon[0]
    y = @balloon[1] + SAY_TAIL + SAY_PAD_Y
    w = @balloon[2]
    @gfx.fill_rect(x + 8, y, w - 16, @balloon[3] - SAY_TAIL - SAY_PAD_Y * 2, COL_FACE)
    @gfx.set_font(:ja, 16)
    lines = @pages[@page]
    i = 0
    while i < lines.length
      @gfx.draw_text(x + SAY_PAD_X, y + 1 + i * SAY_LINE_H, lines[i], COL_BG)
      i += 1
    end
    @dirty = true
  end

  # The picture of POST /image waits in memory, decoded and no larger than the
  # screen (stackchan_decode.cpp).
  def show_image(ms)
    img = @gfx.create_image(StackChan::PICTURE)
    return [503, failure("no memory for the picture")] unless img
    @lift = 0
    w = img[:width]
    h = img[:height]
    drop_picture
    @picture = [img[:id], (@w - w) / 2, (@h - h) / 2]
    @gfx.fill_rect(0, 0, @w, @h, COL_BG)
    draw_picture
    draw_taking if @taking
    show("image", ms)
    @dirty = true
    [200, "{\"ok\":true,\"width\":#{w},\"height\":#{h},\"duration_ms\":#{ms}}"]
  end

  # Again where a mark was over it: what is around it is black.
  def draw_picture
    erase(TAKING_BOX)
    @gfx.draw_image(@picture[0], x: @picture[1], y: @picture[2])
  end

  def drop_picture
    @gfx.delete_image(@picture[0]) if @picture
    @picture = nil
  end

  def set_face(name)
    @face = name
    @smile_until = nil
    wear(FACES[name])
    StackChan.face = name
  end

  def wear(look)
    @eye_w, @lid, @mouth, @mark = look
  end

  # --- drawing ---------------------------------------------------------------

  def layout(w, h)
    @w = w
    @h = h
    sx = w / DESIGN_W.to_f
    sy = h / DESIGN_H.to_f
    @sc = sx < sy ? sx : sy
    @cx = w / 2
    @cy = h / 2
  end

  def px(v)
    (v * @sc).to_i
  end

  def redraw
    @gfx.fill_rect(0, 0, @w, @h, COL_BG)
    # What each part shows now, and the box it is in.
    @left_key = nil
    @right_key = nil
    @mouth_key = nil
    @mark_key = nil
    @left_box = nil
    @right_box = nil
    @mouth_box = nil
    @mark_box = nil
    @net_key = nil
    draw_net
    draw_taking if @taking
    draw_face(Machine.board_millis)
    @gfx.present
    @dirty = false
  end

  def erase(box)
    @gfx.fill_rect(box[0], box[1], box[2], box[3], COL_BG) if box
  end

  def draw_face(now)
    dy = (Math.sin(2 * Math::PI * (now % BREATH_CYCLE_MS) / BREATH_CYCLE_MS) * BREATH_AMP * @sc).to_i
    dy = dy / 4 - @lift if @lift > 0
    w = @eye_w + ((BLINK_WEIGHT - @eye_w) * blink(now)).to_i
    r = px(EYE_R)
    r = 2 if r < 2
    y = @cy + px(EYE_DY) + dy
    d = px(EYE_DX)
    # The face turned about its middle: one eye lower, the mouth aside.
    turn = @tilt * Math::PI / 180.0
    ty = (Math.sin(turn) * d).to_i

    key = [y, w, @lid, @tilt]
    if key != @left_key
      @left_key = key
      erase(@left_box)
      erase(@right_box)
      @left_box = draw_eye(@cx - d, y - ty, r, w, @lid + @tilt * 10)
      @right_box = draw_eye(@cx + d, y + ty, r, w, @tilt * 10 - @lid)
      @dirty = true
    end

    my = @cy + px(MOUTH_DY) + dy
    open = mouth_open
    key = [my, open, @tilt]
    if key != @mouth_key
      @mouth_key = key
      erase(@mouth_box)
      @mouth_box = draw_mouth(@cx - (Math.sin(turn) * px(MOUTH_DY - EYE_DY)).to_i, my, open, turn)
      @dirty = true
    end

    key = mark_key(now, dy)
    if key != @mark_key
      @mark_key = key
      erase(@mark_box)
      @mark_box = key ? draw_mark(key) : nil
      @dirty = true
    end
  end

  # The face's own mouth, or one that goes with the sound.
  def mouth_open
    heard = StackChan.mouth
    return @mouth unless heard
    MOUTH_SHUT + heard * (MOUTH_WIDE - MOUTH_SHUT) / 100 / MOUTH_STEP * MOUTH_STEP
  end

  # 0.0 open .. 1.0 shut
  def blink(now)
    case @blink
    when :open
      return 0.0 if now < @blink_at
      @blink = :closing
      @blink_at = now
      0.0
    when :closing
      f = (now - @blink_at) / BLINK_MS.to_f
      return f if f < 1.0
      @blink = :opening
      @blink_at = now
      1.0
    else
      f = 1.0 - (now - @blink_at) / BLINK_MS.to_f
      return f if f > 0.0
      @blink = :open
      @blink_at = now + 2000 + rand(4000)
      0.0
    end
  end

  # A white disc and the lid over it: a black rectangle whose edge is at
  # `weight` before it is turned about the eye's centre. It is as small as
  # still covers its side of the disc: the rows a shape touches are the rows
  # that go to the panel.
  def draw_eye(x, y, r, weight, lid)
    @gfx.fill_circle(x, y, r, COL_FACE)
    f = 1.0 - weight / 50.0
    if f > -1.0
      t = lid * Math::PI / 1800.0
      c = Math.cos(t)
      s = Math.sin(t)
      fx = x - f * r * s
      fy = y + f * r * c
      half = f < 0 ? r * Math.sqrt(1.0 - f * f) + 1 : r + 2
      deep = r * (1.0 + f) + 2
      ax = fx - half * c
      ay = fy - half * s
      bx = fx + half * c
      by = fy + half * s
      ex = bx + deep * s
      ey = by - deep * c
      gx = ax + deep * s
      gy = ay - deep * c
      @gfx.fill_triangle(ax.to_i, ay.to_i, bx.to_i, by.to_i, ex.to_i, ey.to_i, COL_BG)
      @gfx.fill_triangle(ax.to_i, ay.to_i, ex.to_i, ey.to_i, gx.to_i, gy.to_i, COL_BG)
    end
    [x - r - 1, y - r - 1, r * 2 + 3, r * 2 + 3]
  end

  def draw_mouth(x, y, weight, turn)
    t = weight / 100.0
    w = px(90 - 30 * t)
    h = px(6 + 44 * t)
    return draw_turned_mouth(x, y, w / 2, h / 2, turn) if turn != 0
    r = px(16 * t)
    cap = (w < h ? w : h) / 2
    r = cap if r > cap
    @gfx.fill_round_rect(x - w / 2, y - h / 2, w, h, r, COL_FACE)
    [x - w / 2 - 1, y - h / 2 - 1, w + 2, h + 2]
  end

  # Square corners: two triangles.
  def draw_turned_mouth(x, y, a, b, turn)
    c = Math.cos(turn)
    s = Math.sin(turn)
    ux = (a * c).to_i
    uy = (a * s).to_i
    vx = (-b * s).to_i
    vy = (b * c).to_i
    @gfx.fill_triangle(x - ux - vx, y - uy - vy, x + ux - vx, y + uy - vy, x + ux + vx, y + uy + vy, COL_FACE)
    @gfx.fill_triangle(x - ux - vx, y - uy - vy, x + ux + vx, y + uy + vy, x - ux + vx, y - uy + vy, COL_FACE)
    w = ux.abs + vx.abs + 1
    h = uy.abs + vy.abs + 1
    [x - w, y - h, w * 2 + 1, h * 2 + 1]
  end

  # [mark, y, how it is turned], nil without one
  def mark_key(now, dy)
    case @mark
    when :heart then [:heart, @cy + px(-70) + dy, now % 1000 < 500 ? 15 : 20]
    when :angry then [:angry, @cy + px(-72) + dy, now / TICK_MS % 21]
    end
  end

  def draw_mark(key)
    kind, y, turn = key
    if kind == :heart
      x = @cx + px(108)
      s = px(12)
      draw_heart(x, y, s, turn)
      return [x - s * 2, y - s - 2, s * 4 + 1, s * 2 + s * 3 / 4]
    else
      x = @cx + px(72)
      n = px(14)
      draw_anger(x, y, n, turn * 0.3)
      n += 3
    end
    [x - n, y - n, n * 2 + 1, n * 2 + 1]
  end

  def draw_heart(x, y, s, deg)
    t = deg * Math::PI / 180.0
    c = Math.cos(t)
    n = Math.sin(t)
    lobe = (s * 0.7).to_i
    hx = s / 2 * c
    hy = s / 2 * n
    @gfx.fill_circle((x - hx).to_i, (y - hy).to_i, lobe, COL_RED)
    @gfx.fill_circle((x + hx).to_i, (y + hy).to_i, lobe, COL_RED)
    @gfx.fill_triangle((x - s * c).to_i, (y - s * n).to_i, (x + s * c).to_i, (y + s * n).to_i,
                       (x - 1.5 * s * n).to_i, (y + 1.5 * s * c).to_i, COL_RED)
  end

  # Six orange strokes around a point.
  def draw_anger(x, y, s, phase)
    k = 0
    while k < 6
      a = phase + k * Math::PI / 3
      c = Math.cos(a) * s
      n = Math.sin(a) * s
      @gfx.draw_thick_line((x + c * 0.4).to_i, (y + n * 0.4).to_i, (x + c).to_i, (y + n).to_i, 2, COL_ORANGE)
      k += 1
    end
  end

  # The address, or what is wrong with WiFi, below where the face breathes.
  def draw_net
    @wifi_at = Machine.board_millis
    info = FmrbApp.wifi_info
    if info && info[:connected]
      key = info[:ip].to_s
      text = key
    elsif info && info[:ssid].to_s.length > 0
      key = "connecting"
      text = "WiFi 接続中"
    else
      key = "off"
      text = "WiFi 未接続"
    end
    return if key == @net_key
    @net_key = key
    Log.info("stackchan_control: WiFi #{key}")
    @gfx.fill_rect(0, @h - 20, @w, 20, COL_BG)
    if text == key
      @gfx.set_font(:default)
      @gfx.draw_text(4, @h - 11, text, COL_DIM)
    else
      @gfx.set_font(:ja, 16)
      @gfx.draw_text(4, @h - 18, text, COL_WAIT)
    end
    @dirty = true
  end
end
