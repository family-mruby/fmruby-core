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
#   - it blinks and breathes; the mouth moves only when something is said
#     (which nothing does yet)
#   - only a part whose shape or place changed is drawn again
#
# The address is small in the bottom left corner; without WiFi a line there
# says so instead.
#
# POST /face, /look and /gesture come through the module StackChan (picoruby-fmrb-stackchan). To
# answer another path, add it to #answer (and to s_routes in main/drivers/
# stackchan/stackchan_api.c).

class StackChanControlApp < FmrbApp
  TICK_MS = 50
  WIFI_POLL_MS = 1000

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

  # name => [yaw, pitch, milliseconds] one after the other; nil stays
  GESTURES = {
    "nod" => [[nil, 22, 250], [nil, 10, 250], [nil, 22, 250], [nil, 10, 250]],
    "shake" => [[-15, nil, 250], [15, nil, 250], [-15, nil, 250], [0, nil, 250]],
    "tilt" => [[10, 20, 500]],
    "home" => [[0, 10, 1000]]
  }
  TILT_DEG = 10               # the face's, with the gesture of that name

  def on_create
    layout(@user_area_width, @user_area_height)
    @blink = :open
    @blink_at = Machine.board_millis + 2000 + rand(4000)
    @wifi_at = nil
    @net_key = nil
    @tilt = 0
    JSON.parse("{}")          # set the parser up now, not in the first request
    StackChan.serve
    set_face("neutral")
    redraw
    Log.info("stackchan_control: #{@w}x#{@h}")
  end

  def on_resize(new_width, new_height)
    layout(new_width, new_height)
    redraw
  end

  def on_update
    t0 = Machine.board_millis
    StackChan.beat
    handle_request
    draw_net if @wifi_at.nil? || t0 - @wifi_at >= WIFI_POLL_MS
    draw_face(t0)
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
    begin
      status, json = answer(path, body)
    rescue => e
      Log.error("stackchan_control: #{path}: #{e.class} #{e.message}")
      status = 500
      json = failure("the app failed")
    end
    StackChan.reply(id, status, json)
  end

  # [HTTP status, JSON] for one request.
  def answer(path, body)
    msg = parse(body)
    return [400, failure("the body is not a JSON object")] unless msg
    case path
    when "/face" then post_face(msg)
    when "/look" then post_look(msg)
    when "/gesture" then post_gesture(msg)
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
    name = msg["gesture"]
    return [400, failure("gesture is missing")] unless name.is_a?(String)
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

  def set_face(name)
    @face = name
    @eye_w, @lid, @mouth, @mark = FACES[name]
    StackChan.face = name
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
    draw_face(Machine.board_millis)
    @gfx.present
    @dirty = false
  end

  def erase(box)
    @gfx.fill_rect(box[0], box[1], box[2], box[3], COL_BG) if box
  end

  def draw_face(now)
    dy = (Math.sin(2 * Math::PI * (now % BREATH_CYCLE_MS) / BREATH_CYCLE_MS) * BREATH_AMP * @sc).to_i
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
    key = [my, @mouth, @tilt]
    if key != @mouth_key
      @mouth_key = key
      erase(@mouth_box)
      @mouth_box = draw_mouth(@cx - (Math.sin(turn) * px(MOUTH_DY - EYE_DY)).to_i, my, @mouth, turn)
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
