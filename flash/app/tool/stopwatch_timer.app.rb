# Presentation timer: the startup app of the M5Stack StopWatch
# (doc/stopwatch_timer/plan.md). It shows the time left as large digits and a
# ring that shrinks, changes colour and vibrates when little is left, and at
# zero turns red and counts the time over.
#
# Buttons (the board's two GPIO buttons, low when pressed):
#   yellow  start / pause / resume
#   blue    next preset while stopped; held (0.8 s) resets to the preset
# Keys, for the simulator and a keyboard: Enter or Space = yellow,
# N = blue, R = blue held.
#
# Settings: /home/stopwatch.toml (written over BLE in the setup mode, or over
# the serial file transfer). Every key is optional; a missing or broken file
# gives the defaults below.
#
#   presets_min = [5, 10, 15, 20, 30]  # the durations to choose from (1-99 min)
#   warn_min = 2                        # time left when the colour changes (0 = never)
#   vibrate = true                      # vibrate at warn_min and at zero
#   vibrate_strength = 180              # 1-255
#   brightness = 80                     # 1-255, while in use
#   dim_brightness = 8                  # 0-255, after dim_after_sec without a press
#   dim_after_sec = 30                  # 0 = never dim (it never dims while running)
#
# Time is Machine.board_millis (the chip's esp_timer), measured from the
# moment of the press, so a late redraw never delays the count. The screen is
# drawn in parts: a digit's segments only where they changed, the ring only
# the slice that went.

class StopwatchTimerApp < FmrbApp
  SETTINGS = "/home/stopwatch.toml"

  POLL_MS = 20
  LONG_MS = 800
  BAT_POLL_MS = 20000

  # RGB332
  COL_BG = 0x00
  COL_TRACK = 0x24     # the ring's empty part
  COL_RUN = 0x1C       # green
  COL_WARN = 0xF4      # orange
  COL_OVER = 0xE0      # red
  COL_TEXT = 0xB6      # light grey
  COL_DIGIT = 0xFF
  COL_PAUSE = 0x6F     # pale blue

  # Seven-segment digits: a b c d e f g as bits 0-6.
  SEG_MASKS = [0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F]

  DIG_W = 64
  DIG_H = 120
  DIG_T = 12
  DIG_GAP = 14
  COLON_W = 20

  RING_R0 = 198
  RING_R1 = 222

  # M5IOE1: PWM channel 1 drives the motor (the firmware sets the pin up).
  IOE1 = 0x4F
  IOE1_PWM1 = 0x1B
  PM1 = 0x6E
  PM1_VBAT = 0x22
  PM1_VIN = 0x24
  BTN_YELLOW_PIN = 2
  BTN_BLUE_PIN = 1

  def on_create
    @w = @user_area_width
    @h = @user_area_height
    @stopwatch = FmrbConst::BOARD == "stopwatch"
    load_settings
    open_hardware
    @preset = 0
    @state = :ready
    @acc_ms = 0
    @run_t0 = 0
    @warned = false
    @zeroed = false
    @vib = []
    @vib_until = 0
    @vib_on = false
    @btn_y = Btn.new
    @btn_b = Btn.new
    @last_input = Machine.board_millis
    @dimmed = false
    @bat_at = nil
    @bat_text = nil
    set_level(@brightness)
    Log.info("stopwatch_timer: #{@w}x#{@h} presets=#{@presets.inspect} warn=#{@warn_ms / 1000}s " \
             "vibrate=#{@vibrate}/#{@vib_strength} brightness=#{@brightness}/#{@dim_brightness} " \
             "dim_after=#{@dim_after_ms / 1000}s")
    layout
    redraw_all
  end

  def on_resize(new_width, new_height)
    @w = new_width
    @h = new_height
    layout
    redraw_all
  end

  def on_destroy
    motor(false)
    @i2c.close if @i2c
  end

  def on_event(ev)
    if ev[:type] == :key_down
      sc = ev[:scancode]
      if sc == 0x28 || sc == 0x2C       # Enter, Space
        press_yellow
      elsif sc == 0x11                   # N
        press_blue_short
      elsif sc == 0x15                   # R
        press_blue_long
      end
    end
  end

  def on_update
    now = Machine.board_millis
    poll_buttons(now)
    service_vibration(now)
    tick(now)
    poll_battery(now)
    dim_check(now)
    POLL_MS
  end

  # A button sampled every POLL_MS: two equal samples in a row make a level.
  class Btn
    attr_accessor :pin, :raw, :down, :down_at, :long_done

    def initialize
      @pin = nil
      @raw = false
      @down = false
      @down_at = 0
      @long_done = false
    end
  end

  private

  # ---- settings ---------------------------------------------------------

  def load_settings
    @presets = [5, 10, 15, 20, 30]
    @warn_ms = 2 * 60000
    @vibrate = true
    @vib_strength = 180
    @brightness = 80
    @dim_brightness = 8
    @dim_after_ms = 30000
    conf = FmrbToml.load(SETTINGS)
    if conf.nil?
      Log.info("stopwatch_timer: #{SETTINGS}: #{FmrbToml.error}; using the defaults")
      return
    end
    p = conf["presets_min"]
    if p.is_a?(Array)
      list = []
      i = 0
      while i < p.length
        v = p[i]
        list << v if v.is_a?(Integer) && v >= 1 && v <= 99
        i += 1
      end
      if list.length > 0
        @presets = list
      else
        Log.warn("stopwatch_timer: presets_min has no usable value (1-99)")
      end
    end
    v = conf["warn_min"]
    @warn_ms = (v * 60000).to_i if (v.is_a?(Integer) || v.is_a?(Float)) && v >= 0 && v <= 99
    v = conf["vibrate"]
    @vibrate = v if v == true || v == false
    @vib_strength = int_in(conf["vibrate_strength"], 1, 255, @vib_strength)
    @brightness = int_in(conf["brightness"], 1, 255, @brightness)
    @dim_brightness = int_in(conf["dim_brightness"], 0, 255, @dim_brightness)
    v = int_in(conf["dim_after_sec"], 0, 3600, -1)
    @dim_after_ms = v * 1000 if v >= 0
  end

  def int_in(v, lo, hi, default)
    return default unless v.is_a?(Integer)
    return default if v < lo || v > hi
    v
  end

  # ---- hardware: buttons, motor, battery, brightness -------------------

  def open_hardware
    @gpio_y = nil
    @gpio_b = nil
    @i2c = nil
    return unless @stopwatch
    begin
      @gpio_y = GPIO.new(BTN_YELLOW_PIN, GPIO::IN)
      @gpio_b = GPIO.new(BTN_BLUE_PIN, GPIO::IN)
    rescue => e
      Log.warn("stopwatch_timer: buttons: #{e.message}")
    end
    begin
      @i2c = I2C.new(unit: :ESP32_I2C1, sda_pin: FmrbHw::PIN_I2C1_SDA, scl_pin: FmrbHw::PIN_I2C1_SCL)
    rescue => e
      @i2c = nil
      Log.warn("stopwatch_timer: I2C: #{e.message} (no vibration, no battery)")
    end
    motor(false)
  end

  def set_level(level)
    return unless @stopwatch
    @gfx.set_output_level(level)
  end

  def motor(on)
    return unless @i2c
    begin
      if on
        duty = @vib_strength * 4095 / 255
        @i2c.write(IOE1, IOE1_PWM1, duty & 0xFF, ((duty >> 8) & 0x0F) | 0x80)
      else
        @i2c.write(IOE1, IOE1_PWM1, 0, 0)
      end
      @vib_on = on
    rescue => e
      Log.warn("stopwatch_timer: motor: #{e.message}")
    end
  end

  # pattern: [on_ms, off_ms, on_ms, off_ms, ...]
  def vibrate(pattern)
    return unless @vibrate && @i2c
    @vib = pattern.dup
    @vib_next_on = true
    @vib_until = 0
    service_vibration(Machine.board_millis)
  end

  def service_vibration(now)
    return if now < @vib_until
    if @vib.length == 0
      motor(false) if @vib_on
      return
    end
    ms = @vib.shift
    motor(@vib_next_on)
    @vib_next_on = !@vib_next_on
    @vib_until = now + ms
  end

  def poll_buttons(now)
    if @gpio_y
      level_y = @gpio_y.read == 0
      level_b = @gpio_b ? @gpio_b.read == 0 : false
      edge(@btn_y, level_y, now, true)
      edge(@btn_b, level_b, now, false)
    end
  end

  def edge(b, level, now, yellow)
    if level != b.raw
      b.raw = level
      return
    end
    if level && !b.down
      b.down = true
      b.down_at = now
      b.long_done = false
      press_yellow if yellow
    elsif level && b.down && !yellow && !b.long_done && now - b.down_at >= LONG_MS
      b.long_done = true
      press_blue_long
    elsif !level && b.down
      b.down = false
      press_blue_short if !yellow && !b.long_done
    end
  end

  # A press while the screen is dim only wakes it.
  def wake
    @last_input = Machine.board_millis
    if @dimmed
      @dimmed = false
      set_level(@brightness)
      Log.info("stopwatch_timer: wake")
      return true
    end
    false
  end

  def dim_check(now)
    return if @dimmed || @dim_after_ms == 0 || @state == :running || @state == :over
    if now - @last_input >= @dim_after_ms
      @dimmed = true
      set_level(@dim_brightness)
      Log.info("stopwatch_timer: dim")
    end
  end

  def poll_battery(now)
    return unless @i2c
    return if @bat_at && now - @bat_at < BAT_POLL_MS
    @bat_at = now
    begin
      vb = @i2c.read(PM1, 2, PM1_VBAT)
      vi = @i2c.read(PM1, 2, PM1_VIN)
      mv = vb.getbyte(0) | (vb.getbyte(1) << 8)
      vin = vi.getbyte(0) | (vi.getbyte(1) << 8)
    rescue => e
      Log.warn("stopwatch_timer: battery: #{e.message}")
      return
    end
    pct = (mv - 3300) * 100 / (4150 - 3300)
    pct = 0 if pct < 0
    pct = 100 if pct > 100
    text = vin > 4000 ? "USB #{pct}%" : "#{pct}%"
    if text != @bat_text
      Log.info("stopwatch_timer: battery #{mv} mV, vin #{vin} mV (#{text})") if @bat_text.nil?
      @bat_text = text
      draw_battery
      @gfx.present
    end
  end

  # ---- the timer --------------------------------------------------------

  def total_ms
    @presets[@preset] * 60000
  end

  def elapsed_ms(now)
    @state == :running || @state == :over ? @acc_ms + (now - @run_t0) : @acc_ms
  end

  def press_yellow
    return if wake
    now = Machine.board_millis
    if @state == :ready || @state == :paused || @state == :paused_over
      @run_t0 = now
      @state = elapsed_ms(now) >= total_ms ? :over : :running
      vibrate([40])
      Log.info("stopwatch_timer: start #{@presets[@preset]} min (elapsed #{@acc_ms} ms)")
    else
      @acc_ms += now - @run_t0
      @state = @state == :over ? :paused_over : :paused
      vibrate([40])
      Log.info("stopwatch_timer: pause at #{@acc_ms} ms")
    end
    draw_state_label
    draw_ring_full
    tick(now, true)
  end

  def press_blue_short
    return if wake
    return unless @state == :ready
    @preset = (@preset + 1) % @presets.length
    redraw_time
  end

  def press_blue_long
    wake
    @state = :ready
    @acc_ms = 0
    @warned = false
    @zeroed = false
    vibrate([40, 80, 40])
    Log.info("stopwatch_timer: reset (#{@presets[@preset]} min)")
    redraw_time
  end

  def redraw_time
    @shown_secs = nil
    @shown_color = nil
    draw_state_label
    draw_preset_label
    draw_ring_full
    tick(Machine.board_millis, true)
  end

  # What the screen should show now; draws only what changed.
  def tick(now, force = false)
    el = elapsed_ms(now)
    total = total_ms
    left = total - el
    if (@state == :running) && left <= 0
      @state = :over
      draw_state_label
    end
    if @state == :running || @state == :over
      if !@warned && @warn_ms > 0 && @warn_ms < total && left <= @warn_ms
        @warned = true
        vibrate([150, 120, 150])
        Log.info("stopwatch_timer: #{@warn_ms / 1000} s left")
      end
      if !@zeroed && left <= 0
        @zeroed = true
        vibrate([900])
        Log.info("stopwatch_timer: time up")
      end
    end
    if left > 0
      secs = (left + 999) / 1000
      color = (@warn_ms > 0 && left <= @warn_ms && @state != :ready) ? COL_WARN : COL_RUN
    else
      secs = (-left) / 1000
      color = COL_OVER
    end
    color = COL_PAUSE if @state == :paused || @state == :paused_over
    return if !force && secs == @shown_secs && color == @shown_color
    color_changed = color != @shown_color
    @shown_secs = secs
    @shown_color = color
    draw_digits(secs, color_changed)
    draw_ring(left, total, color, color_changed)
    @gfx.present
  end

  # ---- drawing ----------------------------------------------------------

  def layout
    @cx = @w / 2
    @cy = @h / 2
    @ring = @w >= 400 && @h >= 400
    @dig_y = @cy - DIG_H / 2 - 6
    total_w = 4 * DIG_W + 2 * DIG_GAP + 2 * DIG_GAP + COLON_W
    x = @cx - total_w / 2
    @dig_x = [x, x + DIG_W + DIG_GAP]
    @colon_x = x + 2 * DIG_W + 2 * DIG_GAP
    x2 = @colon_x + COLON_W + DIG_GAP
    @dig_x << x2
    @dig_x << x2 + DIG_W + DIG_GAP
    @shown_mask = [nil, nil, nil, nil]
  end

  def redraw_all
    @gfx.clear(COL_BG)
    @shown_mask = [nil, nil, nil, nil]
    @shown_secs = nil
    @shown_color = nil
    @arc_deg = nil
    draw_state_label
    draw_preset_label
    draw_battery
    draw_ring_full
    tick(Machine.board_millis, true)
  end

  def center_text(y, text, color, size, box_w)
    @gfx.set_text_size(size)
    @gfx.fill_rect(@cx - box_w / 2, y, box_w, 8 * size, COL_BG)
    tw = @gfx.text_width(text)
    @gfx.draw_text(@cx - tw / 2, y, text, color)
    @gfx.set_text_size(1)
  end

  def draw_state_label
    label =
      case @state
      when :ready then "READY"
      when :running then "RUN"
      when :paused, :paused_over then "PAUSE"
      else "OVER"
      end
    color = @state == :over || @state == :paused_over ? COL_OVER : COL_TEXT
    center_text(@dig_y - 46, label, color, 3, 200)
  end

  def draw_preset_label
    center_text(@dig_y + DIG_H + 26, "#{@presets[@preset]} min", COL_TEXT, 3, 220)
  end

  def draw_battery
    return unless @bat_text
    center_text(@dig_y + DIG_H + 80, @bat_text, COL_TEXT, 2, 140)
  end

  def draw_digits(secs, all)
    mins = secs / 60
    mins = 99 if mins > 99
    s = secs % 60
    vals = [mins / 10, mins % 10, s / 10, s % 10]
    color = @shown_color
    i = 0
    while i < 4
      mask = SEG_MASKS[vals[i]]
      old = all ? nil : @shown_mask[i]
      draw_segments(@dig_x[i], @dig_y, mask, old, color)
      @shown_mask[i] = mask
      i += 1
    end
    if all
      r = DIG_T / 2 + 1
      @gfx.fill_circle(@colon_x + COLON_W / 2, @dig_y + DIG_H / 3, r, color)
      @gfx.fill_circle(@colon_x + COLON_W / 2, @dig_y + DIG_H * 2 / 3, r, color)
    end
  end

  # Draws the segments of mask that old does not have (all of them when old
  # is nil) and clears those that went.
  def draw_segments(x, y, mask, old, color)
    t = DIG_T
    h2 = DIG_H / 2
    vl = h2 - t - t / 2     # a vertical segment's length
    seg = 0
    while seg < 7
      bit = 1 << seg
      now_on = (mask & bit) != 0
      was_on = old.nil? ? !now_on : (old & bit) != 0
      if now_on != was_on || old.nil?
        case seg
        when 0 then sx = x + t; sy = y; sw = DIG_W - 2 * t; sh = t
        when 1 then sx = x + DIG_W - t; sy = y + t; sw = t; sh = vl
        when 2 then sx = x + DIG_W - t; sy = y + h2 + t / 2; sw = t; sh = vl
        when 3 then sx = x + t; sy = y + DIG_H - t; sw = DIG_W - 2 * t; sh = t
        when 4 then sx = x; sy = y + h2 + t / 2; sw = t; sh = vl
        when 5 then sx = x; sy = y + t; sw = t; sh = vl
        else sx = x + t; sy = y + h2 - t / 2; sw = DIG_W - 2 * t; sh = t
        end
        if now_on
          @gfx.fill_round_rect(sx, sy, sw, sh, t / 2, color)
        else
          @gfx.fill_rect(sx, sy, sw, sh, COL_BG)
        end
      end
      seg += 1
    end
  end

  def draw_ring_full
    @arc_deg = nil
  end

  # The ring: the time left, clockwise from the top. Only the slice between
  # the old and the new end is drawn, unless the colour changed.
  def draw_ring(left, total, color, all)
    return unless @ring
    deg = left > 0 ? (left * 360 + total - 1) / total : 0
    deg = 360 if deg > 360
    deg = 360 if @state == :ready
    deg = 360 if left <= 0     # over: the whole ring in red
    if all || @arc_deg.nil?
      arc(0, deg, color) if deg > 0
      arc(deg, 360, COL_TRACK) if deg < 360
    elsif deg < @arc_deg
      arc(deg, @arc_deg, COL_TRACK)
    elsif deg > @arc_deg
      arc(@arc_deg, deg, color)
    end
    @arc_deg = deg
  end

  # a0..a1 in degrees clockwise from the top (0-360).
  def arc(a0, a1, color)
    s = a0 + 270
    e = a1 + 270
    if e <= 360
      @gfx.fill_arc(@cx, @cy, RING_R0, RING_R1, s, e, color)
    elsif s >= 360
      @gfx.fill_arc(@cx, @cy, RING_R0, RING_R1, s - 360, e - 360, color)
    else
      @gfx.fill_arc(@cx, @cy, RING_R0, RING_R1, s, 360, color)
      @gfx.fill_arc(@cx, @cy, RING_R0, RING_R1, 0, e - 360, color)
    end
  end
end
