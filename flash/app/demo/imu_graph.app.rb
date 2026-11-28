# IMU Graph: the accelerometers of two step sensors as live line graphs,
# one panel per sensor (x, y, z and the magnitude m, in mg, over the last
# WINDOW_S seconds).
#
# - Sensors: subscribes to asterism/*/step/pedometer/accel (the raw values
#   of the step sensor app at 20 Hz, flash/app/test/step_sensor.app.rb).
#   The first two nodes whose values arrive are sensor 1 and 2, unless
#   /home/body_sound.toml (else /app/demo/body_sound.toml, shared with Body
#   Sound) names them (node1, node2). A slot silent for TAKEOVER_MS is given
#   to a new node. S swaps the panels, R finds the sensors again.
# - Drawing: a sweep, as on an oscilloscope. Each value draws the four
#   short segments from the previous one and clears a narrow strip ahead of
#   them, so a value costs the same whatever the window holds; the whole
#   panel is drawn again only when its scale changes, after a pause, a swap
#   or a resize. The numbers in the header are drawn at most every
#   NUMBERS_MS.
# - Scale: fixed +-2000 mg, or (A) automatic: the smallest of SCALES that
#   holds the panel's last window, checked once a second.
# - Keys: Space or P pause / go on, A automatic / fixed scale, S swap, R
#   find the sensors again.
# - Network: FmrbAsterism::Link (node and router from FmrbAsterism.settings),
#   connecting again every 3 s; link_up subscribes after every connect.
#
# From the PC (fmruby-core), two fake sensors:
#   ruby tools/imu/step_send.rb --accel 60 --node fake-a
#   ruby tools/imu/step_send.rb --accel 60 --node fake-b --phase 120

class ImuGraphApp < FmrbApp
  APP = "imugraph"
  CONF_FILES = ["/home/body_sound.toml", "/app/demo/body_sound.toml"]
  WINDOW_S = 6
  N = 120               # values in the window (20 Hz)
  GAP = 6               # pixels cleared ahead of the newest value
  TAKEOVER_MS = 10000
  STALE_MS = 3000
  NUMBERS_MS = 100
  FIXED = 2000
  SCALES = [250, 500, 1000, 2000, 4000, 8000, 16000]
  BG = 0x25
  GRAPH_BG = 0x00
  GRID = 0x49
  GRID2 = 0x24
  INK = 0xFF
  DIM = 0x92
  NAMES = ["X", "Y", "Z", "M"]
  COLORS = [0xE4, 0x1C, 0x7F, 0xFC]

  def on_create
    @node = ["", ""]
    @fixed = [false, false]
    load_conf
    @seen_at = [0, 0]
    @count = [0, 0]
    @hist = [new_hist, new_hist]
    @scale = [FIXED, FIXED]
    @auto = false
    @paused = false
    @num_at = [0, 0]
    @num_dirty = [true, true]
    @auto_at = 0
    @panel_sec = [-1, -1]
    @status_key = ""
    @link = ::FmrbAsterism::Link.new(self, APP, tag: "imu_graph", wifi_wait_ms: 0)
    layout
    draw_all
    Log.info("imu_graph: #{@w}x#{@h}, nodes #{@node[0]}/#{@node[1]}, router #{@link.router}")
  end

  def on_destroy
    @link.close
  end

  def on_resize(new_width, new_height)
    layout
    draw_all
  end

  # Four rings of N values (x, y, z, m).
  def new_hist
    h = []
    a = 0
    while a < 4
      h << Array.new(N, 0)
      a += 1
    end
    h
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
      k += 1
    end
  end

  def read_file(path)
    File.open(path, "r") { |f| f.read }
  rescue
    nil
  end

  # ---- layout and drawing ----

  def layout
    @w = @user_area_width
    @h = @user_area_height
    @small = @h >= 360 ? 2 : 1
    @top_h = 8 * @small + 6
    @ph = (@h - @top_h) / 2
    @head_h = 8 * @small + 8
    @label_w = 6 * 6 * @small + 4
    @gx = 4 + @label_w
    @gw = @w - @gx - 6
    @gh = @ph - @head_h - 4
    @thick = @small
  end

  def panel_y(i)
    @top_h + i * @ph
  end

  def graph_y(i)
    panel_y(i) + @head_h
  end

  def draw_all
    clear_user_area(BG)
    draw_top
    draw_panel(0)
    draw_panel(1)
    @gfx.present
  end

  def draw_top
    sz = @small
    @gfx.set_font(:default)
    @gfx.set_text_size(sz)
    @gfx.fill_rect(0, 0, @w / 2 + 40, @top_h, BG)
    mode = @auto ? "auto scale" : "+-#{FIXED} mg"
    t = "IMU GRAPH  #{WINDOW_S} s  #{mode}"
    t = "#{t}  PAUSED" if @paused
    @gfx.draw_text(4, 3, t, @paused ? 0xFC : INK)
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
    maxw = 28 * 6 * sz
    t = @gfx.fit_text(t, maxw, "..", nil, :default) if t.length * 6 * sz > maxw
    @gfx.set_font(:default)
    @gfx.set_text_size(sz)
    x = @w / 2 + 40
    @gfx.fill_rect(x, 0, @w - x, @top_h, BG)
    ok = @link.connected?
    tx = @w - 4 - t.length * 6 * sz
    @gfx.fill_circle(tx - 6 * sz, 3 + 4 * sz, 3 * sz, ok ? 0x1C : 0xE0)
    @gfx.draw_text(tx, 3, t, ok ? 0xB6 : 0xEC)
    @gfx.set_text_size(1)
    @status_key = t
  end

  # The header: the sensor's node and its current values in their colours
  # (also the legend).
  def draw_head(i, now)
    sz = @small
    y = panel_y(i)
    @gfx.set_font(:default)
    @gfx.set_text_size(sz)
    @gfx.fill_rect(0, y, @w, @head_h, BG)
    age = @seen_at[i] > 0 ? now - @seen_at[i] : -1
    age = 0 if @seen_at[i] > 0 && age < 0
    live = age >= 0 && age <= STALE_MS
    n = @node[i].empty? ? "waiting for a sensor" : @node[i]
    n = "#{n} (no data)" if !@node[i].empty? && !live
    vx = @w - 4 - 4 * 9 * 6 * sz
    n = @gfx.fit_text("#{i + 1} #{n}", vx - 12 - 4, "..", nil, :default)
    @gfx.draw_text(4, y + 4, n, live ? INK : DIM)
    if @count[i] > 0
      j = (@count[i] - 1) % N
      a = 0
      while a < 4
        v = @hist[i][a][j]
        x = vx + a * 9 * 6 * sz
        @gfx.fill_rect(x, y + 4 + 2 * sz, 4 * sz, 4 * sz, COLORS[a])
        @gfx.draw_text(x + 6 * sz, y + 4, "#{NAMES[a]} #{v}", COLORS[a])
        a += 1
      end
    end
    @gfx.set_text_size(1)
    @num_dirty[i] = false
    @num_at[i] = now
  end

  def col_x(c)
    @gx + (c % N) * @gw / N
  end

  def val_y(i, v)
    s = @scale[i]
    v = s if v > s
    v = -s if v < -s
    graph_y(i) + @gh / 2 - v * (@gh / 2 - 1) / s
  end

  # The grid lines inside the columns x .. x + w - 1.
  def grid(i, x, w)
    gy = graph_y(i)
    @gfx.fill_rect(x, gy + @gh / 2, w, 1, GRID)
    @gfx.fill_rect(x, gy + @gh / 4, w, 1, GRID2)
    @gfx.fill_rect(x, gy + @gh * 3 / 4, w, 1, GRID2)
  end

  def segment(i, c)
    return if c <= 0 || c % N == 0
    p = (c - 1) % N
    j = c % N
    x0 = col_x(c - 1)
    x1 = col_x(c)
    h = @hist[i]
    a = 0
    while a < 4
      y0 = val_y(i, h[a][p])
      y1 = val_y(i, h[a][j])
      if @thick > 1
        @gfx.draw_thick_line(x0, y0, x1, y1, @thick, COLORS[a])
      else
        @gfx.draw_line(x0, y0, x1, y1, COLORS[a])
      end
      a += 1
    end
  end

  # The strip after column c: cleared so the newest value stands out.
  def clear_ahead(i, c)
    x = col_x(c) + 1 + @thick
    w = @gw / N + GAP
    w = @gx + @gw - x if x + w > @gx + @gw
    return if w <= 0
    @gfx.fill_rect(x, graph_y(i), w, @gh, GRAPH_BG)
    grid(i, x, w)
  end

  def draw_panel(i)
    now = Machine.board_millis
    draw_head(i, now)
    gy = graph_y(i)
    @gfx.fill_rect(0, gy, @gx, @gh, BG)
    @gfx.fill_rect(@gx, gy, @gw, @gh, GRAPH_BG)
    grid(i, @gx, @gw)
    sz = @small
    @gfx.set_font(:default)
    @gfx.set_text_size(sz)
    s = @scale[i]
    @gfx.draw_text(4, gy, "+#{s}", DIM)
    @gfx.draw_text(4, gy + @gh / 2 - 4 * sz, "0", DIM)
    @gfx.draw_text(4, gy + @gh - 8 * sz, "-#{s}", DIM)
    @gfx.set_text_size(1)
    n = @count[i]
    c = n - N + 1
    c = 1 if c < 1
    while c < n
      segment(i, c)
      c += 1
    end
    clear_ahead(i, n - 1) if n > 0
  end

  # The scale that holds the window (automatic mode).
  def fit_scale(i)
    h = @hist[i]
    top = 0
    n = @count[i] < N ? @count[i] : N
    a = 0
    while a < 4
      r = h[a]
      j = 0
      while j < n
        v = r[j]
        v = -v if v < 0
        top = v if v > top
        j += 1
      end
      a += 1
    end
    k = 0
    while k < SCALES.size - 1 && SCALES[k] < top * 11 / 10
      k += 1
    end
    SCALES[k]
  end

  # ---- sensors ----

  def slot_for(src, now)
    return 0 if @node[0] == src
    return 1 if @node[1] == src
    i = 0
    while i < 2
      if !@fixed[i] && (@node[i].empty? || now - @seen_at[i] > TAKEOVER_MS)
        Log.info("imu_graph: sensor #{i + 1} is #{src}")
        @node[i] = src
        @seen_at[i] = now
        @count[i] = 0
        draw_panel(i) unless @paused
        return i
      end
      i += 1
    end
    -1
  end

  def link_up(link)
    @sub = link.conn.subscribe("*/step/pedometer/accel", depth: 32) { |v, info| accel_value(info.node.to_s, v) }
  end

  def link_down(link)
    @sub = nil
  end

  def accel_value(src, v)
    return unless v.is_a?(Hash)
    x = v["x"]
    y = v["y"]
    z = v["z"]
    return unless x.is_a?(Integer) && y.is_a?(Integer) && z.is_a?(Integer)
    now = Machine.board_millis
    i = slot_for(src, now)
    return if i < 0
    @num_dirty[i] = true if @seen_at[i] == 0 || now - @seen_at[i] > STALE_MS
    @seen_at[i] = now
    m = v["m"]
    m = ::Math.sqrt(x * x + y * y + z * z).to_i unless m.is_a?(Integer)
    c = @count[i]
    j = c % N
    h = @hist[i]
    h[0][j] = x
    h[1][j] = y
    h[2][j] = z
    h[3][j] = m
    @count[i] = c + 1
    @num_dirty[i] = true
    return if @paused
    clear_ahead(i, c)
    segment(i, c)
    @drawn = true
  end

  def swap
    t = @node[0]; @node[0] = @node[1]; @node[1] = t
    t = @fixed[0]; @fixed[0] = @fixed[1]; @fixed[1] = t
    t = @seen_at[0]; @seen_at[0] = @seen_at[1]; @seen_at[1] = t
    t = @count[0]; @count[0] = @count[1]; @count[1] = t
    t = @hist[0]; @hist[0] = @hist[1]; @hist[1] = t
    t = @scale[0]; @scale[0] = @scale[1]; @scale[1] = t
    draw_all
  end

  def rediscover
    i = 0
    while i < 2
      unless @fixed[i]
        @node[i] = ""
        @seen_at[i] = 0
        @count[i] = 0
      end
      i += 1
    end
    draw_all
  end

  # ---- input and the loop ----

  def on_event(ev)
    return unless ev[:type] == :key_down
    sc = ev[:scancode]
    if sc == FmrbConst::KEY_SPACE || sc == 0x13 # p
      @paused = !@paused
      if @paused
        draw_top
        @gfx.present
      else
        draw_all
      end
    elsif sc == 0x04                            # a
      @auto = !@auto
      unless @auto
        @scale = [FIXED, FIXED]
      else
        @scale = [fit_scale(0), fit_scale(1)]
      end
      draw_all
    elsif sc == 0x16                            # s
      swap
    elsif sc == 0x15                            # r
      rediscover
    end
  end

  def on_update
    now = Machine.board_millis
    @drawn = false
    begin
      @link.update
    rescue => e
      @link.lost("#{e.class}: #{e.message}")
    end
    if status_text != @status_key
      draw_status
      @drawn = true
    end
    unless @paused
      if @auto && now - @auto_at >= 1000
        @auto_at = now
        i = 0
        while i < 2
          s = fit_scale(i)
          if s != @scale[i]
            @scale[i] = s
            draw_panel(i)
            @drawn = true
          end
          i += 1
        end
      end
      i = 0
      while i < 2
        sec = @seen_at[i] > 0 ? (now - @seen_at[i]) / 1000 : -1
        if sec != @panel_sec[i]
          @panel_sec[i] = sec
          @num_dirty[i] = true
        end
        if @num_dirty[i] && now - @num_at[i] >= NUMBERS_MS
          draw_head(i, now)
          @drawn = true
        end
        i += 1
      end
    end
    @gfx.present if @drawn
    20
  end
end
