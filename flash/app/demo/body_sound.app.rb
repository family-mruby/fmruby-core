# Body Sound: two step sensors worn on the body play notes when they are
# shaken and move the arms (or a leg) of a big stick figure on the screen.
#
# - Sensors: subscribes to asterism/*/step/pedometer/accel (the raw values
#   of the step sensor app, flash/app/test/step_sensor.app.rb: x, y, z, m,
#   m_peak, dyn, dyn_peak, rise in mg at 20 Hz). The first two nodes whose
#   values arrive become sensor 1 and 2, unless /home/body_sound.toml (else
#   the sample next to this app, /app/demo/body_sound.toml) names them
#   (node1, node2). A slot silent for TAKEOVER_MS is given to a new node.
#   S swaps the two, R forgets the nodes found and finds them again.
# - Body parts: part1 / part2 in the settings (right_hand, left_hand,
#   right_foot, left_foot; default the two hands). P switches sensor 2
#   between the left hand and the left foot.
# - Picture: the tilt of each sensor (atan2(x, z)) raises its limb, a hit
#   flicks it further and throws a ring and sparks from its tip. C takes the
#   sensors' current tilt as the resting pose. A step on
#   .../pedometer/step from one of the two makes the figure hop.
# - Sound: a hit is dyn_peak (else dyn) reaching hit_mg (default 300; Up /
#   Down change it by 50). The harder the hit, the louder and the higher the
#   note: a hand plays a pentatonic note on a pulse channel (the right hand
#   high, the left hand low), a foot a kick (triangle) and a snare (noise).
#   Very hard hits add a crash. A sensor can hit again once dyn_peak falls
#   under 60% of hit_mg, or REARM_MS after its last hit.
# - Keys (the demo goes on without the network): 1 or A hit sensor 1, 2 or
#   L hit sensor 2, Space both, S swap, P hand / foot, C rest pose, Up /
#   Down threshold, R find the sensors again, H key help.
# - Network: FmrbAsterism::Link (node and router from FmrbAsterism.settings),
#   connecting again every 3 s; link_up subscribes after every connect.
#
# From the PC (fmruby-core), two fake sensors:
#   ruby tools/imu/step_send.rb --accel 60 --node fake-a
#   ruby tools/imu/step_send.rb --accel 60 --node fake-b --phase 120

class BodySoundApp < FmrbApp
  APP = "body"
  CONF_FILES = ["/home/body_sound.toml", "/app/demo/body_sound.toml"]
  FRAME_MS = 16
  REARM_MS = 300
  TAKEOVER_MS = 10000
  STALE_MS = 3000
  FULL_MG = 1500        # hit_mg + this is the hardest hit (level 100)
  BG = 0x25
  PANEL_BG = 0x4A
  INK = 0xFF
  COLORS = [0xF4, 0x1F] # sensor 1 orange, sensor 2 cyan
  DIM = 0x92
  PARTS = ["right_hand", "left_hand", "right_foot", "left_foot"]
  PART_JA = ["右手", "左手", "右足", "左足"]
  # Pentatonic notes (Hz) from soft to hard.
  HIGH_NOTES = [523, 587, 659, 784, 880, 1047, 1175, 1319]
  LOW_NOTES = [196, 220, 247, 294, 330, 392, 440, 494]

  def on_create
    @seed = 7
    @thr = 300
    @node = ["", ""]
    @fixed = [false, false]
    @part = [0, 1]
    load_conf
    @seen_at = [0, 0]
    @sx = [0.0, 0.0]
    @sz = [1000.0, 1000.0]
    @cal = [0.0, 0.0]
    @dyn = [0, 0]
    @meter = [0.0, 0.0]
    @armed = [true, true]
    @hit_at = [0, 0]
    @flash_until = [0, 0]
    @swing = [0.0, 0.0]
    @phi = [40.0, 40.0]
    @tip = [[0, 0], [0, 0]]
    @hits = [0, 0]
    @last_steps = {}
    @hop_at = 0
    @particles = []
    @rings = []
    @off_at = [0, 0, 0, 0]
    @panel_dirty = [true, true]
    @panel_at = [0, 0]
    @panel_sec = [-1, -1]
    @help = true
    @status_key = ""
    @audio = FmrbAudio.new(self)
    @link = ::FmrbAsterism::Link.new(self, APP, tag: "body_sound", wifi_wait_ms: 0)
    @last_tick = Machine.board_millis
    layout
    draw_all
    Log.info("body_sound: #{@w}x#{@h}, nodes #{@node[0]}/#{@node[1]}, hit #{@thr} mg, router #{@link.router}")
  end

  def on_destroy
    i = 0
    while i < 4
      @audio.note_off(i)
      i += 1
    end
    @link.close
  end

  def on_resize(new_width, new_height)
    layout
    draw_all
  end

  def load_conf
    conf = nil
    i = 0
    while conf.nil? && i < CONF_FILES.size
      text = read_file(CONF_FILES[i])
      conf = ::FmrbToml.parse(text) if text
      i += 1
    end
    return unless conf.is_a?(Hash)
    k = 0
    while k < 2
      n = conf["node#{k + 1}"].to_s
      unless n.empty?
        @node[k] = n
        @fixed[k] = true
      end
      p = PARTS.index(conf["part#{k + 1}"].to_s)
      @part[k] = p if p
      k += 1
    end
    t = conf["hit_mg"]
    @thr = t if t.is_a?(Integer) && t > 0
  end

  def read_file(path)
    File.open(path, "r") { |f| f.read }
  rescue
    nil
  end

  def rnd(n)
    @seed = (@seed * 1103515245 + 12345) & 0x7FFFFFFF
    (@seed >> 8) % n
  end

  # ---- layout and drawing ----

  def layout
    @w = @user_area_width
    @h = @user_area_height
    @k = @h / 240.0
    @small = @h >= 360 ? 2 : 1
    @big = @h >= 360 ? 2 : 1
    @top_h = 10 * @small + 4
    @panel_h = (44 * @k).to_i
    @stage_y = @top_h
    @stage_h = @h - @top_h - @panel_h
    @cx = @w / 2
    @ground = @stage_y + @stage_h - (8 * @k).to_i
    # The figure's own scale: a hand raised straight up during a hop still
    # stays inside the stage (196 units from the ground up).
    @f = (@ground - @stage_y - 4) / 196.0
  end

  def draw_all
    clear_user_area(BG)
    draw_top
    @panel_dirty = [true, true]
    draw_panel(0, Machine.board_millis)
    draw_panel(1, Machine.board_millis)
    draw_stage(Machine.board_millis)
    @gfx.present
  end

  def draw_top
    sz = @small
    @gfx.set_font(:default)
    @gfx.set_text_size(sz)
    @gfx.fill_rect(0, 0, @w, @top_h, BG)
    t = "BODY SOUND  hit #{@thr} mg"
    @gfx.draw_text(4, 2, t, INK)
    @gfx.set_text_size(1)
    if @help
      @gfx.draw_text(4 + (t.length + 2) * 6 * sz, 2 + 4 * (sz - 1), "1/2 hit S swap P foot C rest Up/Dn R H", DIM)
    end
    draw_status
  end

  def status_text
    st = @link.state
    return "online" if st == :connected
    return "reconnecting" if st == :reconnecting
    r = @link.reason.to_s
    r.empty? ? st.to_s : "#{st}: #{r}"
  end

  def draw_status
    t = status_text
    sz = @small
    maxw = 30 * 6 * sz
    t = @gfx.fit_text(t, maxw, "..", nil, :default) if t.length * 6 * sz > maxw
    @gfx.set_font(:default)
    @gfx.set_text_size(sz)
    x = @w - 4 - t.length * 6 * sz - 10 * sz
    @gfx.fill_rect(x, 0, @w - x, @top_h, BG)
    ok = @link.connected?
    @gfx.fill_circle(@w - 4 - t.length * 6 * sz - 6 * sz, 2 + 4 * sz, 3 * sz, ok ? 0x1C : 0xE0)
    @gfx.draw_text(@w - 4 - t.length * 6 * sz, 2, t, ok ? 0xB6 : 0xEC)
    @gfx.set_text_size(1)
    @status_key = t
  end

  def part_name(i)
    PART_JA[@part[i]]
  end

  def hand?(i)
    @part[i] < 2
  end

  def draw_panel(i, now)
    pw = @w / 2 - 6
    px = i == 0 ? 4 : @w / 2 + 2
    py = @h - @panel_h + 2
    ph = @panel_h - 4
    col = COLORS[i]
    @gfx.fill_round_rect(px, py, pw, ph, 4, PANEL_BG)
    @gfx.fill_rect(px, py, 6, ph, col)
    @gfx.set_font(:ja, 16)
    @gfx.set_text_size(@big)
    @gfx.draw_text(px + 12, py + 3, "#{i + 1} #{part_name(i)}", col)
    th = 16 * @big
    @gfx.set_font(:default)
    @gfx.set_text_size(@small)
    nx = px + 12 + 5 * 16 * @big
    n = @node[i].empty? ? "waiting for a sensor" : @node[i]
    age = @seen_at[i] > 0 ? now - @seen_at[i] : -1
    age = 0 if @seen_at[i] > 0 && age < 0
    n = "#{n} (no data)" if !@node[i].empty? && (age < 0 || age > STALE_MS)
    n = @gfx.fit_text(n, px + pw - 4 - nx, "..", nil, :default)
    @gfx.draw_text(nx, py + 3, n, age >= 0 && age <= STALE_MS ? INK : DIM)
    # Level meter: the last dyn_peak (decaying), the threshold as a tick.
    mx = px + 12
    my = py + th + 6
    mw = pw - 20
    mh = ph - th - 9
    mh = 4 if mh < 4
    @gfx.fill_rect(mx, my, mw, mh, 0x00)
    full = @thr + FULL_MG
    v = @meter[i].to_i
    v = full if v > full
    bw = v * mw / full
    @gfx.fill_rect(mx, my, bw, mh, v >= @thr ? col : 0x6D) if bw > 0
    tx = mx + @thr * mw / full
    @gfx.fill_rect(tx, my - 2, 2, mh + 4, 0xFC)
    @gfx.set_text_size(1)
    @panel_dirty[i] = false
    @panel_at[i] = now
  end

  # Where the end of a segment of length len at angle phi (degrees from
  # straight down, positive away from the body on side dir) is.
  def seg_end(x, y, phi, len, dir)
    a = phi * 3.14159265 / 180.0
    [x + (dir * ::Math.sin(a) * len).to_i, y + (::Math.cos(a) * len).to_i]
  end

  def draw_stage(now)
    k = @f
    @gfx.fill_rect(0, @stage_y, @w, @stage_h, BG)
    # floor
    @gfx.fill_rect(0, @ground, @w, 2, 0x49)
    hop = 0
    if @hop_at > 0 && now - @hop_at < 280
      hop = (::Math.sin((now - @hop_at) * 3.14159 / 280.0) * 16 * k).to_i
    end
    hip_y = @ground - (66 * k).to_i - hop
    neck_y = hip_y - (56 * k).to_i
    sh_y = neck_y + (8 * k).to_i
    th = (7 * k).to_i
    th = 3 if th < 3
    # Limbs: sensor i drives the limb of its part; the rest idle.
    sway = ::Math.sin(now / 600.0) * 6
    limb = 0
    while limb < 4
      dir = (limb % 2 == 0) ? -1 : 1 # right side of the figure on the screen's left
      s = sensor_of(limb)
      col = INK
      if s >= 0
        phi = @phi[s]
        bend = 25 + @swing[s] * 0.5
        col = now < @flash_until[s] ? COLORS[s] : 0xDB
      elsif limb < 2
        phi = 25 + sway
        bend = 20
      else
        phi = 8 - sway / 2
        bend = -10
      end
      if limb < 2
        a = seg_end(@cx + dir * (10 * k).to_i, sh_y, phi, 32 * k, dir)
        b = seg_end(a[0], a[1], phi + bend, 30 * k, dir)
        limb_line(@cx, sh_y, a[0], a[1], th, col)
        limb_line(a[0], a[1], b[0], b[1], th, col)
        @gfx.fill_circle(b[0], b[1], (6 * k).to_i, col)
      else
        a = seg_end(@cx + dir * (8 * k).to_i, hip_y, phi, 34 * k, dir)
        shin = phi - (bend < 0 ? 0 : bend) * 0.6
        shin = 0 if shin < 0
        b = seg_end(a[0], a[1], shin, 32 * k + hop, dir)
        limb_line(@cx, hip_y, a[0], a[1], th, col)
        limb_line(a[0], a[1], b[0], b[1], th, col)
        @gfx.fill_round_rect(b[0] - (dir < 0 ? (12 * k).to_i : 0), b[1] - 3, (12 * k).to_i, (6 * k).to_i, 2, col)
      end
      @tip[s] = b if s >= 0
      limb += 1
    end
    # body and head
    @gfx.fill_rect(@cx - (th + 2) / 2, neck_y, th + 2, hip_y - neck_y, INK)
    hr = (18 * k).to_i
    hy = neck_y - hr + 2
    @gfx.fill_circle(@cx, hy, hr, INK)
    # antenna: its ball takes the colour of the last hit
    ay = hy - hr - (12 * k).to_i
    limb_line(@cx, hy - hr, @cx + (4 * k).to_i, ay, 2, INK)
    lit = -1
    lit = 0 if now < @flash_until[0]
    lit = 1 if now < @flash_until[1] && (lit < 0 || @hit_at[1] > @hit_at[0])
    @gfx.fill_circle(@cx + (4 * k).to_i, ay, (5 * k).to_i, lit >= 0 ? COLORS[lit] : 0xE0)
    ex = (6 * k).to_i
    ey = hy - (3 * k).to_i
    er = (3 * k).to_i
    er = 2 if er < 2
    @gfx.fill_circle(@cx - ex, ey, er, BG)
    @gfx.fill_circle(@cx + ex, ey, er, BG)
    if lit >= 0
      @gfx.fill_circle(@cx, hy + (7 * k).to_i, (5 * k).to_i, BG)
    else
      @gfx.fill_rect(@cx - (6 * k).to_i, hy + (7 * k).to_i, (12 * k).to_i, 2, BG)
    end
    draw_effects(now)
  end

  # A thick segment with round ends: a quad of two triangles (solid at any
  # angle) and a disc at each end.
  def limb_line(x0, y0, x1, y1, th, col)
    dx = x1 - x0
    dy = y1 - y0
    len = ::Math.sqrt(dx * dx + dy * dy)
    r = th / 2
    r = 1 if r < 1
    if len >= 1
      ox = (-dy * r / len).to_i
      oy = (dx * r / len).to_i
      @gfx.fill_triangle(x0 + ox, y0 + oy, x1 + ox, y1 + oy, x1 - ox, y1 - oy, col)
      @gfx.fill_triangle(x0 + ox, y0 + oy, x1 - ox, y1 - oy, x0 - ox, y0 - oy, col)
    end
    @gfx.fill_circle(x0, y0, r, col)
    @gfx.fill_circle(x1, y1, r, col)
  end

  # The sensor (0, 1) wearing a limb (0 right hand, 1 left hand, 2 right
  # foot, 3 left foot), or -1.
  def sensor_of(limb)
    return 0 if @part[0] == limb
    return 1 if @part[1] == limb
    -1
  end

  def draw_effects(now)
    top = @stage_y
    bottom = @stage_y + @stage_h
    i = 0
    while i < @rings.size
      r = @rings[i]
      age = now - r[2]
      rad = (8 + age * 0.25) * @k
      if rad < @stage_h / 2
        rr = rad.to_i
        if r[1] - rr - 2 > top && r[1] + rr + 2 < bottom
          @gfx.draw_circle(r[0], r[1], rr, r[3])
          @gfx.draw_circle(r[0], r[1], rr + 2, r[3]) if rr > 4
        end
      end
      i += 1
    end
    sz = (4 * @k).to_i
    sz = 3 if sz < 3
    i = 0
    while i < @particles.size
      p = @particles[i]
      y = p[1].to_i
      @gfx.fill_rect(p[0].to_i, y, sz, sz, p[5]) if y > top && y < bottom - sz
      i += 1
    end
  end

  def step_effects(dt, now)
    f = dt / 16.0
    i = 0
    keep = []
    while i < @particles.size
      p = @particles[i]
      p[0] += p[2] * f
      p[1] += p[3] * f
      p[3] += 0.25 * f
      p[4] -= dt
      keep << p if p[4] > 0
      i += 1
    end
    @particles = keep
    rk = []
    i = 0
    while i < @rings.size
      rk << @rings[i] if now - @rings[i][2] < 450
      i += 1
    end
    @rings = rk
  end

  # ---- hits, sound ----

  def hit(i, mg, now)
    lvl = (mg - @thr) * 100 / FULL_MG
    lvl = 0 if lvl < 0
    lvl = 100 if lvl > 100
    vol = 7 + lvl * 8 / 100
    ms = 140 + lvl * 2
    part = @part[i]
    if part < 2
      ch = part # right hand: pulse 1, left hand: pulse 2
      notes = part == 0 ? HIGH_NOTES : LOW_NOTES
      @audio.note_on(ch, notes[lvl * 7 / 100], vol, part == 0 ? 2 : 1, 0)
      @off_at[ch] = now + ms
    else
      @audio.note_on(2, 70 + lvl, 15, 0, 0)       # kick
      @off_at[2] = now + 120
      @audio.note_on(3, 6, vol, 0, 0)             # snare
      @off_at[3] = now + 90
    end
    if lvl >= 70
      @audio.note_on(3, 2, 12, 0, 0)              # crash
      @off_at[3] = now + 220
    end
    @hits[i] += 1
    @hit_at[i] = now
    @flash_until[i] = now + 160
    @swing[i] += 40 + lvl * 0.6
    @swing[i] = 110.0 if @swing[i] > 110
    @meter[i] = mg.to_f if mg > @meter[i]
    @panel_dirty[i] = true
    t = @tip[i]
    @rings << [t[0], t[1], now, COLORS[i]]
    n = 8 + lvl / 8
    j = 0
    while j < n && @particles.size < 100
      a = rnd(628) / 100.0
      sp = (2 + rnd(30) / 10.0 + lvl / 25.0) * @k
      c = rnd(3) == 0 ? 0xFF : COLORS[i]
      @particles << [t[0].to_f, t[1].to_f, ::Math.cos(a) * sp, ::Math.sin(a) * sp - 1.5, 500 + rnd(400), c]
      j += 1
    end
  end

  def key_hit(i)
    now = Machine.board_millis
    hit(i, @thr + 200 + rnd(1300), now)
  end

  def audio_tick(now)
    c = 0
    while c < 4
      t = @off_at[c]
      if t > 0 && now >= t
        @audio.note_off(c)
        @off_at[c] = 0
      end
      c += 1
    end
  end

  # ---- sensors ----

  # The slot (0, 1) of a node, giving it a free one if it has none; -1.
  def slot_for(src, now)
    return 0 if @node[0] == src
    return 1 if @node[1] == src
    i = 0
    while i < 2
      if !@fixed[i] && (@node[i].empty? || now - @seen_at[i] > TAKEOVER_MS)
        Log.info("body_sound: sensor #{i + 1} is #{src}")
        @node[i] = src
        @seen_at[i] = now
        @cal[i] = 0.0
        @panel_dirty[i] = true
        return i
      end
      i += 1
    end
    -1
  end

  def link_up(link)
    c = link.conn
    @sub = c.subscribe("*/step/pedometer/accel", depth: 32) { |v, info| accel_value(info.node.to_s, v) }
    @step_sub = c.subscribe("*/step/pedometer/step", depth: 16) { |v, info| step_value(info.node.to_s, v) }
  end

  def link_down(link)
    @sub = nil
    @step_sub = nil
  end

  def accel_value(src, v)
    return unless v.is_a?(Hash)
    now = Machine.board_millis
    i = slot_for(src, now)
    return if i < 0
    @panel_dirty[i] = true if @seen_at[i] == 0 || now - @seen_at[i] > STALE_MS
    @seen_at[i] = now
    x = v["x"]
    z = v["z"]
    if x.is_a?(Integer) && z.is_a?(Integer)
      @sx[i] = @sx[i] * 0.4 + x * 0.6
      @sz[i] = @sz[i] * 0.4 + z * 0.6
    end
    d = v["dyn_peak"]
    d = v["dyn"] unless d.is_a?(Integer)
    return unless d.is_a?(Integer)
    @dyn[i] = d
    if d > @meter[i]
      @meter[i] = d.to_f
      @panel_dirty[i] = true
    end
    if @armed[i]
      if d >= @thr
        hit(i, d, now)
        @armed[i] = false
      end
    elsif d < @thr * 6 / 10 || now - @hit_at[i] >= REARM_MS
      @armed[i] = true
      if d >= @thr && now - @hit_at[i] >= REARM_MS
        hit(i, d, now)
        @armed[i] = false
      end
    end
  end

  def step_value(src, v)
    return unless v.is_a?(Hash)
    return unless src == @node[0] || src == @node[1]
    steps = v["steps"]
    return unless steps.is_a?(Integer)
    prev = @last_steps[src]
    @last_steps[src] = steps
    @hop_at = Machine.board_millis if prev && steps > prev
  end

  def tilt(i)
    ::Math.atan2(@sx[i], @sz[i]) * 180.0 / 3.14159265
  end

  def calibrate
    i = 0
    while i < 2
      @cal[i] = tilt(i) if @seen_at[i] > 0
      i += 1
    end
    Log.info("body_sound: rest pose #{@cal[0].to_i} / #{@cal[1].to_i} deg")
  end

  def move_limbs(dt, now)
    f = dt / 16.0
    i = 0
    while i < 2
      base = hand?(i) ? 40.0 : 10.0
      d = 0.0
      if @seen_at[i] > 0 && now - @seen_at[i] <= STALE_MS
        d = tilt(i) - @cal[i]
        d -= 360 if d > 180
        d += 360 if d < -180
        d *= 0.5 unless hand?(i)
      end
      target = base + d + @swing[i] * (hand?(i) ? 1.0 : 0.6)
      lo = 0.0
      hi = hand?(i) ? 175.0 : 100.0
      target = lo if target < lo
      target = hi if target > hi
      @phi[i] += (target - @phi[i]) * (f * 0.35 > 1 ? 1 : f * 0.35)
      g = f > 4 ? 4.0 : f
      @swing[i] *= 1.0 - 0.12 * g
      @meter[i] *= 1.0 - 0.1 * g
      i += 1
    end
  end

  def swap
    t = @node[0]; @node[0] = @node[1]; @node[1] = t
    t = @fixed[0]; @fixed[0] = @fixed[1]; @fixed[1] = t
    t = @seen_at[0]; @seen_at[0] = @seen_at[1]; @seen_at[1] = t
    t = @cal[0]; @cal[0] = @cal[1]; @cal[1] = t
    t = @sx[0]; @sx[0] = @sx[1]; @sx[1] = t
    t = @sz[0]; @sz[0] = @sz[1]; @sz[1] = t
    @panel_dirty = [true, true]
    Log.info("body_sound: swapped, sensor 1 #{@node[0]}, sensor 2 #{@node[1]}")
  end

  def rediscover
    i = 0
    while i < 2
      unless @fixed[i]
        @node[i] = ""
        @seen_at[i] = 0
      end
      i += 1
    end
    @panel_dirty = [true, true]
  end

  # ---- input and the loop ----

  def on_event(ev)
    return unless ev[:type] == :key_down
    sc = ev[:scancode]
    if sc == 0x1E || sc == 0x04       # 1, a
      key_hit(0)
    elsif sc == 0x1F || sc == 0x0F    # 2, l
      key_hit(1)
    elsif sc == FmrbConst::KEY_SPACE
      key_hit(0)
      key_hit(1)
    elsif sc == 0x16                  # s
      swap
    elsif sc == 0x13                  # p
      @part[1] = @part[1] == 1 ? 3 : 1
      @panel_dirty[1] = true
    elsif sc == 0x06                  # c
      calibrate
    elsif sc == FmrbConst::KEY_UP
      @thr += 50
      @thr = 2000 if @thr > 2000
      draw_top
      @panel_dirty = [true, true]
    elsif sc == FmrbConst::KEY_DOWN
      @thr -= 50
      @thr = 100 if @thr < 100
      draw_top
      @panel_dirty = [true, true]
    elsif sc == 0x15                  # r
      rediscover
    elsif sc == 0x0B                  # h
      @help = !@help
      draw_top
    end
  end

  def on_update
    now = Machine.board_millis
    dt = now - @last_tick
    dt = 100 if dt > 100
    @last_tick = now
    begin
      @link.update
    rescue => e
      @link.lost("#{e.class}: #{e.message}")
    end
    audio_tick(now)
    move_limbs(dt, now)
    step_effects(dt, now)
    draw_top if status_text != @status_key
    i = 0
    while i < 2
      sec = @seen_at[i] > 0 ? (now - @seen_at[i]) / 1000 : -1
      if sec != @panel_sec[i]
        @panel_sec[i] = sec
        @panel_dirty[i] = true
      end
      @panel_dirty[i] = true if @meter[i] > 20 && now - @panel_at[i] >= 50
      draw_panel(i, now) if @panel_dirty[i] && now - @panel_at[i] >= 40
      i += 1
    end
    draw_stage(now)
    @gfx.present
    FRAME_MS
  end
end
