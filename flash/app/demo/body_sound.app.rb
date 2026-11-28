# Body Sound: two step sensors worn on the body play sound and move the
# arms (or a leg) of a big stick figure on the screen. Every sound change is
# also drawn, so the demo can be followed with the sound off.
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
# - Modes (M cycles them; mode in the settings):
#   HITS        a shake over hit_mg plays a note on the hand's pulse
#               channel, the harder the higher and louder (today's demo).
#   CONTINUOUS  each hand holds a voice on its pulse channel that follows
#               the motion: tilt around x (atan2(x, |z|)) glides through a
#               two-octave pentatonic scale, the roll (atan2(y, |z|)) picks
#               the timbre (pulse width 12.5 / 25 / 50 %), and the movement
#               (dyn_peak, or how fast the tilt changes) sets the volume, so
#               the voice swells while the hand moves and falls silent when
#               it rests. Shakes are silent but drive the arpeggio.
#   BOTH        the voices, plus the shakes as percussion: a hand's hit is a
#               triangle note (pitch from the strength) and a noise tick.
# - Effects: echo (E): a hit repeats twice, quieter and shorter, every
#   echo_ms. Arpeggio: shaking at 1.5 shakes/s or faster makes the voice
#   run up its chord (root, 3rd and 5th steps of the scale, octave), faster
#   the faster the shakes. Flip: the board upside down (z < -400 mg) plays
#   an octave higher, in every mode.
# - Feet: a foot plays a kick (triangle) and a snare (noise) in every mode.
#   Very hard hits add a crash.
# - Picture: the tilt of each sensor (atan2(x, z)) raises its limb, a hit
#   flicks it further and throws a ring with the instrument's name and
#   sparks from its tip; each echo throws a fainter ring. A sounding voice
#   is a halo at the hand (size = volume, colour = timbre) with the note
#   name. Each panel shows the note in large letters, the waveform as drawn
#   (its width = timbre, its height = volume), the scale with the note lit,
#   and the shake meter with the threshold. C takes the sensors' current
#   tilt as the resting pose. A step on .../pedometer/step from one of the
#   two makes the figure hop.
# - Keys (the demo goes on without the network): 1 or A hit sensor 1, 2 or
#   L hit sensor 2, Space both (a hit also swells the voice), Left / Right
#   move the voices' pitch by a scale step, T next timbre, O octave, M mode,
#   E echo, S swap, P hand / foot, C rest pose, Up / Down threshold, R find
#   the sensors again, H key help.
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
  SOFT = 0xB6
  PARTS = ["right_hand", "left_hand", "right_foot", "left_foot"]
  PART_JA = ["右手", "左手", "右足", "左足"]
  MODES = ["hits", "continuous", "both"]
  MODE_LABEL = ["HITS ONLY", "CONTINUOUS", "BOTH"]
  # Hit notes (Hz) from soft to hard, with their names.
  HIGH_NOTES = [523, 587, 659, 784, 880, 1047, 1175, 1319]
  HIGH_NAMES = ["C5", "D5", "E5", "G5", "A5", "C6", "D6", "E6"]
  LOW_NOTES = [196, 220, 247, 294, 330, 392, 440, 494]
  LOW_NAMES = ["G3", "A3", "B3", "D4", "E4", "G4", "A4", "B4"]
  # The voices' scale: C pentatonic over two octaves (the left hand an
  # octave lower). Names are the letter; the octave is added.
  SCALE = [262, 294, 330, 392, 440, 523, 587, 659, 784, 880, 1047]
  LETTERS = ["C", "D", "E", "G", "A"]
  ARP_STEPS = [0, 2, 4, 5]
  DUTY_LABEL = ["12%", "25%", "50%"]
  TONE_COLORS = [0xE3, 0xFC, 0x5F] # thin magenta, yellow, hollow green
  FLIP_ON = -400
  FLIP_OFF = -100
  LEGEND_HITS = ["shake  > note", "harder > higher", "roll   > tone", "flip   > +1 oct"]
  LEGEND_CONT = ["tilt   > pitch", "roll   > tone", "move   > volume", "flip   > +1 oct", "shakes > arpeggio"]
  LEGEND_BOTH = ["tilt   > pitch", "roll   > tone", "move   > volume", "flip   > +1 oct", "shakes > arpeggio", "shake  > drums"]
  HELP = ["1 2 Spc  hit", "M mode  E echo", "<- -> pitch", "T tone  O oct", "S swap  P foot", "C rest  R find", "Up/Dn thr  H"]

  def on_create
    @seed = 7
    @thr = 300
    @node = ["", ""]
    @fixed = [false, false]
    @part = [0, 1]
    @mode = 2
    @echo = true
    @echo_ms = 180
    @pitch_deg = 60.0
    @tone_deg = 40.0
    load_conf
    @seen_at = [0, 0]
    @sx = [0.0, 0.0]
    @sy = [0.0, 0.0]
    @sz = [1000.0, 1000.0]
    @cal = [0.0, 0.0]
    @calp = [0.0, 0.0]
    @calr = [0.0, 0.0]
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
    @ch_vol = [0, 0, 0, 0]
    @sched = []
    # The voices (one per hand sensor) and what drives them.
    @energy = [0.0, 0.0]
    @tspeed = [0.0, 0.0]
    @pt_prev = [0.0, 0.0]
    @pt_at = [0, 0]
    @pidx = [5, 5]
    @duty = [1, 1]
    @flip = [false, false]
    @vvol = [0, 0]
    @hit_log = [[], []]
    @arp = [false, false]
    @arp_k = [0, 0]
    @arp_at = [0, 0]
    @s_freq = [0, 0]
    @s_vol = [0, 0]
    @s_duty = [-1, -1]
    @s_at = [0, 0]
    @nudge_p = 0
    @nudge_t = 0
    @nudge_o = false
    # What each panel shows: the note, its place on the strip.
    @show_note = ["--", "--"]
    @show_k = [-1, -1]
    @show_n = [SCALE.size, SCALE.size]
    @pkey = [-1, -1]
    @mode_flash = 0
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
    Log.info("body_sound: #{@w}x#{@h}, nodes #{@node[0]}/#{@node[1]}, hit #{@thr} mg, mode #{MODES[@mode]}, echo #{@echo}, router #{@link.router}")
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
    m = MODES.index(conf["mode"].to_s)
    @mode = m if m
    @echo = false if conf["echo"] == false
    t = conf["echo_ms"]
    @echo_ms = t if t.is_a?(Integer) && t >= 60 && t <= 1000
    t = conf["pitch_deg"]
    @pitch_deg = t.to_f if t.is_a?(Integer) && t >= 10 && t <= 170
    t = conf["tone_deg"]
    @tone_deg = t.to_f if t.is_a?(Integer) && t >= 10 && t <= 170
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
    @top_h = 16 * @small + 4
    @panel_h = 16 * @big + 17 + 25 * @small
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
    @gfx.fill_rect(0, 0, @w, @top_h, BG)
    @gfx.set_text_size(sz)
    @gfx.draw_text(4, 2 + 4 * sz, "BODY SOUND", SOFT)
    x = 4 + 11 * 6 * sz
    @gfx.set_text_size(2 * sz)
    @gfx.draw_text(x, 2, MODE_LABEL[@mode], 0xFC)
    x += (MODE_LABEL[@mode].length + 1) * 12 * sz
    @gfx.set_text_size(sz)
    e = @mode == 1 ? "" : (@echo ? "echo  " : "")
    @gfx.draw_text(x, 2 + 4 * sz, "#{e}hit #{@thr}", e.empty? ? SOFT : 0x1F)
    @gfx.set_text_size(1)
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
    maxw = 20 * 6 * sz
    t = @gfx.fit_text(t, maxw, "..", nil, :default) if t.length * 6 * sz > maxw
    @gfx.set_font(:default)
    @gfx.set_text_size(sz)
    x = @w - 4 - t.length * 6 * sz - 10 * sz
    ty = 2 + 4 * sz
    @gfx.fill_rect(x, 0, @w - x, @top_h, BG)
    ok = @link.connected?
    @gfx.fill_circle(@w - 4 - t.length * 6 * sz - 6 * sz, ty + 4 * sz, 3 * sz, ok ? 0x1C : 0xE0)
    @gfx.draw_text(@w - 4 - t.length * 6 * sz, ty, t, ok ? 0xB6 : 0xEC)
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
    s = @small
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
    @gfx.set_text_size(s)
    nx = px + 12 + 5 * 16 * @big
    n = @node[i].empty? ? "waiting for a sensor" : @node[i]
    age = @seen_at[i] > 0 ? now - @seen_at[i] : -1
    age = 0 if @seen_at[i] > 0 && age < 0
    n = "#{n} (no data)" if !@node[i].empty? && (age < 0 || age > STALE_MS)
    n = @gfx.fit_text(n, px + pw - 4 - nx, "..", nil, :default)
    @gfx.draw_text(nx, py + 3, n, age >= 0 && age <= STALE_MS ? INK : DIM)
    mx = px + 12
    mw = pw - 20
    # Row 2: the note in large letters, the waveform, the volume bar.
    ry = py + th + 4
    rh = 16 * s
    ch = hand?(i) ? @part[i] : 2
    vol = @ch_vol[ch]
    d = tone(i)
    tc = hand?(i) ? TONE_COLORS[d] : INK
    @gfx.set_text_size(2 * s)
    @gfx.fill_rect(mx, ry, 50 * s, rh, 0x00)
    note = hand?(i) ? @show_note[i] : "KICK"
    @gfx.draw_text(mx + 1, ry + 1, note, vol > 0 ? tc : SOFT)
    @gfx.set_text_size(s)
    wx = mx + 52 * s
    ww = mw - 52 * s - 14 * s
    ww = 8 if ww < 8
    @gfx.fill_rect(wx, ry, ww, rh, 0x00)
    draw_wave(wx + 2, ry + 1, ww - 4, rh - 2, hand?(i) ? d : 2, vol, tc)
    vx = wx + ww + 2 * s
    vw = 12 * s
    @gfx.fill_rect(vx, ry, vw, rh, 0x00)
    vh = vol * rh / 15
    @gfx.fill_rect(vx, ry + rh - vh, vw, vh, col) if vh > 0
    # Row 3: the scale, the sounding note lit.
    sy = ry + rh + 3
    sh = 6 * s
    cnt = @show_n[i]
    cw = (mw - (cnt - 1)) / cnt
    j = 0
    while j < cnt
      c = 0x00
      if j == @show_k[i]
        c = vol > 0 ? tc : DIM
      elsif j % 5 == 0 && cnt == SCALE.size
        c = 0x24
      end
      @gfx.fill_rect(mx + j * (cw + 1), sy, cw, sh, c)
      j += 1
    end
    # Row 4: the shake meter (the last dyn_peak, decaying), the threshold.
    my = sy + sh + 3
    mh = 3 * s
    @gfx.fill_rect(mx, my, mw, mh, 0x00)
    full = @thr + FULL_MG
    v = @meter[i].to_i
    v = full if v > full
    bw = v * mw / full
    @gfx.fill_rect(mx, my, bw, mh, v >= @thr ? col : 0x6D) if bw > 0
    tx = mx + @thr * mw / full
    @gfx.fill_rect(tx, my - 1, 2, mh + 2, 0xFC)
    @gfx.set_text_size(1)
    @panel_dirty[i] = false
    @panel_at[i] = now
  end

  # Two periods of a pulse wave of duty d (0 12.5 %, 1 25 %, 2 50 %) whose
  # height is the volume; a flat line when silent.
  def draw_wave(x, y, w, h, d, vol, col)
    mid = y + h / 2
    if vol <= 0
      @gfx.fill_rect(x, mid, w, 1, DIM)
      return
    end
    amp = vol * (h - 2) / 15
    amp = 2 if amp < 2
    top = mid - amp / 2
    bot = top + amp
    per = w / 2
    hi = per * (d == 0 ? 1 : (d == 1 ? 2 : 4)) / 8
    hi = 1 if hi < 1
    k = 0
    while k < 2
      x0 = x + k * per
      @gfx.fill_rect(x0, top, 2, amp + 1, col)
      @gfx.fill_rect(x0, top, hi, 2, col)
      @gfx.fill_rect(x0 + hi, top, 2, amp + 1, col)
      @gfx.fill_rect(x0 + hi, bot - 1, per - hi, 2, col)
      k += 1
    end
  end

  # Where the end of a segment of length len at angle phi (degrees from
  # straight down, positive away from the body on side dir) is.
  def seg_end(x, y, phi, len, dir)
    a = phi * 3.14159265 / 180.0
    [x + (dir * ::Math.sin(a) * len).to_i, y + (::Math.cos(a) * len).to_i]
  end

  def draw_lines(lines, right, y, col)
    s = @small
    i = 0
    while i < lines.size
      t = lines[i]
      x = right ? @w - 4 - t.length * 6 * s : 4
      ly = y + i * 9 * s
      @gfx.draw_text(x, ly, t, col) if ly + 8 * s < @ground
      i += 1
    end
  end

  def draw_legend
    @gfx.set_font(:default)
    @gfx.set_text_size(@small)
    y = @stage_y + 3
    lines = @mode == 0 ? LEGEND_HITS : (@mode == 1 ? LEGEND_CONT : LEGEND_BOTH)
    draw_lines(lines, false, y, SOFT)
    if @echo && @mode != 1
      ly = y + lines.size * 9 * @small
      @gfx.draw_text(4, ly, "hit    > echo", SOFT) if ly + 8 * @small < @ground
    end
    draw_lines(HELP, true, y, DIM) if @help
    @gfx.set_text_size(1)
  end

  def draw_stage(now)
    k = @f
    @gfx.fill_rect(0, @stage_y, @w, @stage_h, BG)
    draw_legend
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
    draw_voices(now)
    draw_effects(now)
    draw_mode_flash(now)
  end

  # A sounding voice: a halo at the hand, its size the volume, its colour the
  # timbre, a second ring an octave up, a wobble while it arpeggiates, and
  # the note's name.
  def draw_voices(now)
    i = 0
    s = @small
    while i < 2
      v = @s_vol[i]
      if v > 0 && hand?(i)
        t = @tip[i]
        c = TONE_COLORS[tone(i)]
        r = ((4 + v * 1.3) * @k).to_i
        r += (::Math.sin(now / 30.0) * 3 * @k).to_i if @arp[i]
        r = 3 if r < 3
        top = @stage_y + 2
        bottom = @ground
        if t[1] - r - 4 > top && t[1] + r + 4 < bottom
          @gfx.draw_circle(t[0], t[1], r, c)
          @gfx.draw_circle(t[0], t[1], r + 1, c)
          @gfx.draw_circle(t[0], t[1], r + 4, c) if octave_up?(i)
        end
        @gfx.set_text_size(s)
        nm = @show_note[i]
        nm = "#{nm} arp" if @arp[i]
        lx = t[0] + r + 4
        lx = t[0] - r - 4 - nm.length * 6 * s if lx + nm.length * 6 * s > @w - 2
        ly = t[1] - 4 * s
        if ly > top && ly < bottom - 8 * s
          @gfx.fill_rect(lx - 1, ly - 1, nm.length * 6 * s + 2, 8 * s + 2, 0x00)
          @gfx.draw_text(lx, ly, nm, c)
        end
        @gfx.set_text_size(1)
      end
      i += 1
    end
  end

  def draw_mode_flash(now)
    return if now >= @mode_flash
    t = MODE_LABEL[@mode]
    sz = 3 * @small
    sz = 2 if @w < t.length * 18 + 8
    tw = t.length * 6 * sz
    y = @stage_y + @stage_h / 2 - 4 * sz
    @gfx.set_text_size(sz)
    @gfx.fill_rect((@w - tw) / 2 - 6, y - 4, tw + 12, 8 * sz + 8, 0x00)
    @gfx.draw_text((@w - tw) / 2, y, t, 0xFC)
    @gfx.set_text_size(1)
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

  # Rings: [x, y, born, colour, label, echo]. A hit's ring carries the
  # instrument and note for its first 400 ms; an echo's ring is thin.
  def draw_effects(now)
    top = @stage_y
    bottom = @stage_y + @stage_h
    s = @small
    @gfx.set_text_size(s)
    i = 0
    while i < @rings.size
      r = @rings[i]
      age = now - r[2]
      rad = (8 + age * 0.25) * @k
      if rad < @stage_h / 2
        rr = rad.to_i
        if r[1] - rr - 2 > top && r[1] + rr + 2 < bottom
          @gfx.draw_circle(r[0], r[1], rr, r[3])
          @gfx.draw_circle(r[0], r[1], rr + 2, r[3]) if rr > 4 && !r[5]
        end
      end
      lb = r[4]
      if !lb.empty? && age < 400
        ly = r[1] - (14 + age * 0.05) * @k - 8 * s
        lx = r[0] - lb.length * 3 * s
        lx = 2 if lx < 2
        lx = @w - 2 - lb.length * 6 * s if lx + lb.length * 6 * s > @w - 2
        if ly > top && ly < bottom - 8 * s
          @gfx.fill_rect(lx - 1, ly.to_i - 1, lb.length * 6 * s + 2, 8 * s + 2, 0x00)
          @gfx.draw_text(lx, ly.to_i, lb, INK)
        end
      end
      i += 1
    end
    @gfx.set_text_size(1)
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

  def play(ch, freq, vol, duty, ms, now)
    @audio.note_on_raw(ch, freq, vol, duty, 0)
    @off_at[ch] = now + ms
    @ch_vol[ch] = vol
  end

  # A later note: [at, ch, freq, vol, duty, ms, sensor].
  def later(at, ch, freq, vol, duty, ms, i)
    @sched << [at, ch, freq, vol, duty, ms, i] if @sched.size < 12 && vol > 0
  end

  def echo(ch, freq, vol, duty, ms, i, now)
    return unless @echo
    later(now + @echo_ms, ch, freq, vol * 6 / 10, duty, ms * 7 / 10, i)
    later(now + 2 * @echo_ms, ch, freq, vol * 3 / 10, duty, ms * 5 / 10, i)
  end

  def ring(i, label, col, echo, now)
    t = @tip[i]
    @rings << [t[0], t[1], now, col, label, echo]
  end

  def hit(i, mg, now)
    lvl = (mg - @thr) * 100 / FULL_MG
    lvl = 0 if lvl < 0
    lvl = 100 if lvl > 100
    vol = 7 + lvl * 8 / 100
    ms = 140 + lvl * 2
    part = @part[i]
    # With the echo, a hand's note ends before its first repeat.
    hms = ms
    hms = @echo_ms * 7 / 10 if @echo && hms > @echo_ms * 7 / 10
    label = ""
    rcol = COLORS[i]
    if part < 2
      notes = part == 0 ? HIGH_NOTES : LOW_NOTES
      k = lvl * 7 / 100
      f = notes[k]
      name = part == 0 ? HIGH_NAMES[k] : LOW_NAMES[k]
      if octave_up?(i)
        f *= 2
        name = up_octave(name)
      end
      if @mode == 0
        d = tone(i)
        play(part, f, vol, d, hms, now) # right hand: pulse 1, left hand: pulse 2
        echo(part, f, vol, d, hms, i, now)
        label = "PULSE #{name}"
        rcol = TONE_COLORS[d]
        @show_note[i] = name
        @show_k[i] = k
        @show_n[i] = notes.size
      elsif @mode == 2
        play(2, f / 2, 15, 0, hms, now) # triangle, an octave down
        nv = 4 + lvl * 9 / 100
        play(3, 1, nv, 0, 50, now)     # a tick on the noise
        echo(2, f / 2, 15, 0, hms, i, now)
        echo(3, 1, nv, 0, 50, i, now)
        label = "TRI #{name}"
      end
    else
      play(2, 70 + lvl, 15, 0, 120, now) # kick
      play(3, 6, vol, 0, 90, now)        # snare
      label = "KICK+SNARE"
    end
    if lvl >= 70 && (part >= 2 || @mode != 1)
      play(3, 2, 12, 0, 220, now)        # crash
      label = "#{label} CRASH"
    end
    @hits[i] += 1
    @hit_at[i] = now
    @hit_log[i] << now
    @hit_log[i].shift if @hit_log[i].size > 8
    @energy[i] = mg.to_f if mg > @energy[i]
    @flash_until[i] = now + 160
    @swing[i] += 40 + lvl * 0.6
    @swing[i] = 110.0 if @swing[i] > 110
    @meter[i] = mg.to_f if mg > @meter[i]
    @panel_dirty[i] = true
    t = @tip[i]
    ring(i, label, rcol, false, now)
    n = 8 + lvl / 8
    j = 0
    while j < n && @particles.size < 100
      a = rnd(628) / 100.0
      sp = (2 + rnd(30) / 10.0 + lvl / 25.0) * @k
      c = rnd(3) == 0 ? 0xFF : rcol
      @particles << [t[0].to_f, t[1].to_f, ::Math.cos(a) * sp, ::Math.sin(a) * sp - 1.5, 500 + rnd(400), c]
      j += 1
    end
  end

  def up_octave(name)
    "#{name[0, name.length - 1]}#{name[name.length - 1].to_i + 1}"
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
        @ch_vol[c] = 0
        # A voice on this channel sounds again from the next frame.
        j = 0
        while j < 2
          @s_freq[j] = 0 if hand?(j) && @part[j] == c
          j += 1
        end
        @panel_dirty[0] = true
        @panel_dirty[1] = true
      end
      c += 1
    end
    return if @sched.empty?
    keep = []
    i = 0
    while i < @sched.size
      e = @sched[i]
      if now >= e[0]
        play(e[1], e[2], e[3], e[4], e[5], now)
        ring(e[6], "", e[1] < 2 ? TONE_COLORS[e[4]] : DIM, true, now)
      else
        keep << e
      end
      i += 1
    end
    @sched = keep
  end

  # ---- the voices ----

  def wrap(d)
    d -= 360 if d > 180
    d += 360 if d < -180
    d
  end

  def deg(a, b)
    ::Math.atan2(a, b) * 180.0 / 3.14159265
  end

  # The tilt the pitch follows (around x; the same either side up).
  def ptilt(i)
    deg(@sx[i], @sz[i].abs)
  end

  # The roll the timbre follows.
  def roll(i)
    deg(@sy[i], @sz[i].abs)
  end

  def tone(i)
    (@duty[i] + @nudge_t) % 3
  end

  def octave_up?(i)
    @flip[i] != @nudge_o
  end

  def shake_rate(i, now)
    l = @hit_log[i]
    n = 0
    j = 0
    while j < l.size
      n += 1 if now - l[j] <= 2000
      j += 1
    end
    n / 2.0
  end

  def voice_tick(now, dt)
    g = dt / 16.0
    g = 4.0 if g > 4
    n = SCALE.size
    i = 0
    while i < 2
      @energy[i] *= 1.0 - 0.035 * g
      @tspeed[i] *= 1.0 - 0.06 * g
      live = @seen_at[i] > 0 && now - @seen_at[i] <= STALE_MS
      # pitch: the tilt across the scale, with some hysteresis
      pos = (n - 1) / 2.0
      if live
        pos = (wrap(ptilt(i) - @calp[i]) + @pitch_deg) / (2 * @pitch_deg) * (n - 1)
      end
      pos = 0.0 if pos < 0
      pos = (n - 1).to_f if pos > n - 1
      @pidx[i] = (pos + 0.5).to_i if (pos - @pidx[i]).abs > 0.65
      # timbre: the roll across three pulse widths
      tp = 1.0
      tp = (wrap(roll(i) - @calr[i]) + @tone_deg) / (2 * @tone_deg) * 2 if live
      tp = 0.0 if tp < 0
      tp = 2.0 if tp > 2
      @duty[i] = (tp + 0.5).to_i if (tp - @duty[i]).abs > 0.65
      # volume: the movement, the shakes (dyn) or the turning
      mv = @energy[i] / (@thr * 2.0)
      sp = @tspeed[i] / 200.0
      mv = sp if sp > mv
      mv = 1.0 if mv > 1
      vol = mv < 0.12 ? 0 : (4 + mv * 9).to_i
      # arpeggio: from the rate of the shakes
      rate = shake_rate(i, now)
      @arp[i] = @mode != 0 && hand?(i) && rate >= 1.5
      k = @pidx[i] + @nudge_p
      if @arp[i]
        ms = (1000.0 / (rate * 3)).to_i
        ms = 60 if ms < 60
        ms = 250 if ms > 250
        if now - @arp_at[i] >= ms
          @arp_at[i] = now
          @arp_k[i] = (@arp_k[i] + 1) % ARP_STEPS.size
        end
        k += ARP_STEPS[@arp_k[i]]
        vol = 9 if vol < 9
      else
        @arp_k[i] = 0
      end
      k -= 5 while k > n - 1
      k = 0 if k < 0
      if vol == 0 || (vol - @vvol[i]).abs >= 2 || vol == 13
        @vvol[i] = vol
      end
      voice_send(i, k, now) if hand?(i)
      i += 1
    end
  end

  def voice_send(i, k, now)
    ch = @part[i]
    want = @mode != 0 && @vvol[i] > 0
    if want
      freq = SCALE[k]
      freq /= 2 if ch == 1
      oct = 4 - ch
      if octave_up?(i)
        freq *= 2
        oct += 1
      end
      d = tone(i)
      vol = @vvol[i]
      shown = "#{LETTERS[k % 5]}#{oct + k / 5}"
      if @show_note[i] != shown || @show_k[i] != k || @show_n[i] != SCALE.size
        @show_note[i] = shown
        @show_k[i] = k
        @show_n[i] = SCALE.size
        @panel_dirty[i] = true
      end
      return if @off_at[ch] > 0
      wait = now - @s_at[i]
      pitch = freq != @s_freq[i] || d != @s_duty[i]
      if (pitch && wait >= 30) || (vol != @s_vol[i] && wait >= 60)
        @audio.note_on_raw(ch, freq, vol, d, 0)
        @s_freq[i] = freq
        @s_duty[i] = d
        @s_vol[i] = vol
        @s_at[i] = now
        @ch_vol[ch] = vol
        @panel_dirty[i] = true
      end
    elsif @s_vol[i] > 0
      @audio.note_off(ch) if @off_at[ch] == 0
      @s_vol[i] = 0
      @s_freq[i] = 0
      @ch_vol[ch] = 0 if @off_at[ch] == 0
      @panel_dirty[i] = true
    end
  end

  def set_mode(m)
    @mode = m
    @sched = []
    @mode_flash = Machine.board_millis + 900
    Log.info("body_sound: mode #{MODES[@mode]}")
    draw_top
    @panel_dirty = [true, true]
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
        @calp[i] = 0.0
        @calr[i] = 0.0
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
    y = v["y"]
    z = v["z"]
    if x.is_a?(Integer) && z.is_a?(Integer)
      @sx[i] = @sx[i] * 0.4 + x * 0.6
      @sz[i] = @sz[i] * 0.4 + z * 0.6
      @sy[i] = @sy[i] * 0.4 + y * 0.6 if y.is_a?(Integer)
      if @flip[i] ? @sz[i] > FLIP_OFF : @sz[i] < FLIP_ON
        @flip[i] = !@flip[i]
        @panel_dirty[i] = true
      end
      # how fast the tilt turns (deg/s), from samples at least 8 ms apart
      pt = ptilt(i)
      ms = now - @pt_at[i]
      if ms >= 8
        if @pt_at[i] > 0 && ms < 500
          sp = wrap(pt - @pt_prev[i]).abs * 1000.0 / ms
          sp = 600.0 if sp > 600
          @tspeed[i] = sp if sp > @tspeed[i]
          @tspeed[i] = @tspeed[i] * 0.7 + sp * 0.3 if sp <= @tspeed[i]
        end
        @pt_prev[i] = pt
        @pt_at[i] = now
      end
    end
    d = v["dyn_peak"]
    d = v["dyn"] unless d.is_a?(Integer)
    return unless d.is_a?(Integer)
    @dyn[i] = d
    @energy[i] = d.to_f if d > @energy[i]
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
      if @seen_at[i] > 0
        @cal[i] = tilt(i)
        @calp[i] = ptilt(i)
        @calr[i] = roll(i)
      end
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
        d = wrap(tilt(i) - @cal[i])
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

  def swap_pair(a)
    t = a[0]
    a[0] = a[1]
    a[1] = t
  end

  def swap
    swap_pair(@node)
    swap_pair(@fixed)
    swap_pair(@seen_at)
    swap_pair(@cal)
    swap_pair(@calp)
    swap_pair(@calr)
    swap_pair(@sx)
    swap_pair(@sy)
    swap_pair(@sz)
    swap_pair(@flip)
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
    elsif sc == 0x10                  # m
      set_mode((@mode + 1) % MODES.size)
    elsif sc == 0x08                  # e
      @echo = !@echo
      Log.info("body_sound: echo #{@echo}")
      draw_top
    elsif sc == 0x17                  # t
      @nudge_t = (@nudge_t + 1) % 3
      @panel_dirty = [true, true]
    elsif sc == 0x12                  # o
      @nudge_o = !@nudge_o
      @panel_dirty = [true, true]
    elsif sc == FmrbConst::KEY_LEFT
      @nudge_p -= 1 if @nudge_p > -SCALE.size
    elsif sc == FmrbConst::KEY_RIGHT
      @nudge_p += 1 if @nudge_p < SCALE.size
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
    voice_tick(now, dt)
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
