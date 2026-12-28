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
# Settings: /home/stopwatch.toml (edited over BLE in the setup mode with the
# Family mruby Console, or over the serial file transfer). When there is no
# such file the app writes one with every key at its default and a comment on
# each (DEFAULTS_TOML below); after that the file is the user's and is never
# written again. A key that is missing or wrong falls back to its default
# alone; a file that is not TOML gives all the defaults. The old single
# `warn_min = 2` still works when there is no `warn`.
#
# Sound (off by default): a short beep at each warning and at zero, through
# FmrbAudio#note_on, which the StopWatch's firmware plays on its ES8311 codec
# (audio_stopwatch.cpp), powering the codec and the amplifier only around it.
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
  COL_TEXT = 0xB6      # light grey
  COL_DIGIT = 0xFF

  # The colour names the settings take ("#RRGGBB" works too).
  COLORS = {
    "green" => 0x1C, "yellow" => 0xFC, "orange" => 0xF4, "red" => 0xE0,
    "blue" => 0x0B, "lightblue" => 0x6F, "cyan" => 0x1F, "purple" => 0x83,
    "pink" => 0xEE, "white" => 0xFF, "gray" => 0x92
  }

  VIB_GAP_MS = 120     # between the pulses of one warning
  BEEP_WARN_HZ = 2000
  BEEP_ZERO_HZ = 1000
  MAX_WARNS = 5

  # Written to SETTINGS when there is none. Every key, its default and what it
  # means.
  DEFAULTS_TOML = <<~TOML
    # StopWatch presentation timer settings. Read when the timer starts
    # (restart it after editing). A wrong value falls back to its default.
    # Colours: green yellow orange red blue lightblue cyan purple pink white
    # gray, or "#RRGGBB".

    # Durations the blue button steps through (minutes, 1-99, in this order)
    presets_min = [3, 5, 10, 15, 20, 30, 40, 50, 60, 70, 80, 90]
    # Duration selected at power-on (minutes; one of presets_min, else the first)
    start_min = 5
    # Warnings, up to 5: when `min` minutes are left (0.1-99, decimals allowed)
    # the colour becomes `color` and it vibrates `vibrate_count` times (0-9)
    # for `vibrate_ms` each (10-2000 ms). Example with two:
    # warn = [{min = 5, color = "yellow", vibrate_count = 1, vibrate_ms = 150},
    #         {min = 1, color = "orange", vibrate_count = 3, vibrate_ms = 150}]
    warn = [{min = 2, color = "orange", vibrate_count = 2, vibrate_ms = 150}]
    # Vibrations at zero (count 0-9, each 10-3000 ms)
    zero_vibrate_count = 1
    zero_vibrate_ms = 900
    # After zero: true = count the time over, false = stay at 00:00
    count_over = true
    # Colours while running, after zero and while paused
    color_run = "green"
    color_over = "red"
    color_pause = "lightblue"
    # Vibrate at all (true/false)
    vibrate = true
    # Vibration strength (1-255)
    vibrate_strength = 180
    # Beep at each warning and at zero, as many times and as long as the
    # vibration (true/false)
    sound = false
    # Beep volume (1-15)
    sound_volume = 5
    # Screen brightness in use (1-255)
    brightness = 80
    # Brightness when dimmed (0-255, 0 = off)
    dim_brightness = 8
    # Dim after this many seconds without a press while stopped (0-3600, 0 = never)
    dim_after_sec = 30
  TOML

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
    i = 0
    while i < @presets.length
      if @presets[i] == @start_min
        @preset = i
        break
      end
      i += 1
    end
    @state = :ready
    @acc_ms = 0
    @run_t0 = 0
    @warned = 0          # how many of @warns have gone off
    @zeroed = false
    @vib = []
    @vib_until = 0
    @vib_on = false
    @beep = []
    @beep_until = 0
    @beep_on = false
    @beep_hz = BEEP_WARN_HZ
    @btn_y = Btn.new
    @btn_b = Btn.new
    @last_input = Machine.board_millis
    @dimmed = false
    @bat_at = nil
    @bat_text = nil
    set_level(@brightness)
    warns = []
    @warns.each { |w| warns << "#{w[:ms] / 1000}s/#{w[:count]}x#{w[:len]}" }
    Log.info("stopwatch_timer: #{@w}x#{@h} presets=#{@presets.inspect} start=#{@presets[@preset]} " \
             "warn=#{warns.inspect} zero=#{@zero_count}x#{@zero_ms} count_over=#{@count_over} " \
             "vibrate=#{@vibrate}/#{@vib_strength} sound=#{@sound}/#{@sound_volume} " \
             "brightness=#{@brightness}/#{@dim_brightness} dim_after=#{@dim_after_ms / 1000}s")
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
    beep_tone(false)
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
    service_beep(now)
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
    @presets = [3, 5, 10, 15, 20, 30, 40, 50, 60, 70, 80, 90]
    @start_min = 5
    @warns = [warn_point(2 * 60000, COLORS["orange"], 2, 150)]
    @zero_count = 1
    @zero_ms = 900
    @count_over = true
    @col_run = COLORS["green"]
    @col_over = COLORS["red"]
    @col_pause = COLORS["lightblue"]
    @vibrate = true
    @vib_strength = 180
    @sound = false
    @sound_volume = 5
    @brightness = 80
    @dim_brightness = 8
    @dim_after_ms = 30000
    unless File.exist?(SETTINGS)
      write_defaults
      return
    end
    conf = FmrbToml.load(SETTINGS)
    if conf.nil?
      Log.warn("stopwatch_timer: #{FmrbToml.error}; using the defaults")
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
        bad("presets_min", p)
      end
    elsif !p.nil?
      bad("presets_min", p)
    end
    @start_min = int_in("start_min", conf["start_min"], 1, 99, @start_min)
    load_warns(conf)
    @zero_count = int_in("zero_vibrate_count", conf["zero_vibrate_count"], 0, 9, @zero_count)
    @zero_ms = int_in("zero_vibrate_ms", conf["zero_vibrate_ms"], 10, 3000, @zero_ms)
    @count_over = bool_in("count_over", conf["count_over"], @count_over)
    @col_run = color_in("color_run", conf["color_run"], @col_run)
    @col_over = color_in("color_over", conf["color_over"], @col_over)
    @col_pause = color_in("color_pause", conf["color_pause"], @col_pause)
    @vibrate = bool_in("vibrate", conf["vibrate"], @vibrate)
    @vib_strength = int_in("vibrate_strength", conf["vibrate_strength"], 1, 255, @vib_strength)
    @sound = bool_in("sound", conf["sound"], @sound)
    @sound_volume = int_in("sound_volume", conf["sound_volume"], 1, 15, @sound_volume)
    @brightness = int_in("brightness", conf["brightness"], 1, 255, @brightness)
    @dim_brightness = int_in("dim_brightness", conf["dim_brightness"], 0, 255, @dim_brightness)
    v = int_in("dim_after_sec", conf["dim_after_sec"], 0, 3600, -1)
    @dim_after_ms = v * 1000 if v >= 0
  end

  def write_defaults
    File.write(SETTINGS, DEFAULTS_TOML)
    Log.info("stopwatch_timer: #{SETTINGS} written with the defaults")
  rescue => e
    Log.warn("stopwatch_timer: #{SETTINGS}: not written (#{e.message}); using the defaults")
  end

  def warn_point(ms, color, count, len)
    { ms: ms, color: color, count: count, len: len }
  end

  # `warn` (a list of {min, color, vibrate_count, vibrate_ms}), or the old
  # single `warn_min`. Kept sorted from the earliest to the latest.
  def load_warns(conf)
    w = conf["warn"]
    if w.nil?
      v = conf["warn_min"]
      return if v.nil?
      if minutes?(v, 0)
        @warns = v == 0 ? [] : [warn_point((v * 60000).to_i, COLORS["orange"], 2, 150)]
      else
        bad("warn_min", v)
      end
      return
    end
    unless w.is_a?(Array)
      bad("warn", w)
      return
    end
    list = []
    i = 0
    while i < w.length && list.length < MAX_WARNS
      e = w[i]
      i += 1
      unless e.is_a?(Hash) && minutes?(e["min"], 0.1)
        bad("warn[#{i - 1}]", e)
        next
      end
      color = color_in("warn[#{i - 1}].color", e["color"], COLORS["orange"])
      count = int_in("warn[#{i - 1}].vibrate_count", e["vibrate_count"], 0, 9, 2)
      len = int_in("warn[#{i - 1}].vibrate_ms", e["vibrate_ms"], 10, 2000, 150)
      list << warn_point((e["min"] * 60000).to_i, color, count, len)
    end
    # Largest time left first: the order they come in.
    j = 1
    while j < list.length
      k = j
      while k > 0 && list[k - 1][:ms] < list[k][:ms]
        t = list[k]
        list[k] = list[k - 1]
        list[k - 1] = t
        k -= 1
      end
      j += 1
    end
    @warns = list
  end

  def minutes?(v, lo)
    (v.is_a?(Integer) || v.is_a?(Float)) && v >= lo && v <= 99
  end

  def bad(key, v)
    Log.warn("stopwatch_timer: #{SETTINGS}: #{key} = #{v.inspect} is not usable; the default is used")
  end

  def bool_in(key, v, default)
    return v if v == true || v == false
    bad(key, v) unless v.nil?
    default
  end

  def color_in(key, v, default)
    return default if v.nil?
    if v.is_a?(String)
      c = COLORS[v]
      return c if c
      if v.length == 7 && v[0] == "#"
        n = v[1, 6].to_i(16)
        if n > 0 || v[1, 6] == "000000"
          return (((n >> 16) & 0xE0) | (((n >> 8) & 0xE0) >> 3) | ((n & 0xFF) >> 6))
        end
      end
    end
    bad(key, v)
    default
  end

  def int_in(key, v, lo, hi, default)
    return default if v.nil?
    unless v.is_a?(Integer) && v >= lo && v <= hi
      bad(key, v)
      return default
    end
    v
  end

  # ---- hardware: buttons, motor, battery, brightness -------------------

  def open_hardware
    @gpio_y = nil
    @gpio_b = nil
    @i2c = nil
    @audio = @sound ? FmrbAudio.new(self) : nil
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

  # The same shape as vibrate: [on_ms, off_ms, on_ms, ...] at hz.
  def beep(pattern, hz)
    return unless @audio
    @beep = pattern.dup
    @beep_hz = hz
    @beep_next_on = true
    @beep_until = 0
    service_beep(Machine.board_millis)
  end

  def service_beep(now)
    return if now < @beep_until
    if @beep.length == 0
      beep_tone(false) if @beep_on
      return
    end
    ms = @beep.shift
    beep_tone(@beep_next_on)
    @beep_next_on = !@beep_next_on
    @beep_until = now + ms
  end

  def beep_tone(on)
    return unless @audio
    if on
      @audio.note_on(0, @beep_hz, @sound_volume)
    else
      @audio.note_off(0)
    end
    @beep_on = on
  end

  # count pulses of len ms, VIB_GAP_MS apart.
  def pulses(count, len)
    a = []
    i = 0
    while i < count
      a << VIB_GAP_MS if i > 0
      a << len
      i += 1
    end
    a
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
    @warned = 0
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
      while @warned < @warns.length && left <= @warns[@warned][:ms]
        w = @warns[@warned]
        @warned += 1
        next if w[:ms] >= total     # longer than the whole time: colour only
        vibrate(pulses(w[:count], w[:len]))
        beep(pulses(w[:count], w[:len]), BEEP_WARN_HZ)
        Log.info("stopwatch_timer: #{w[:ms] / 1000} s left")
      end
      if !@zeroed && left <= 0
        @zeroed = true
        vibrate(pulses(@zero_count, @zero_ms))
        beep(pulses(@zero_count, @zero_ms), BEEP_ZERO_HZ)
        Log.info("stopwatch_timer: time up")
      end
    end
    if left > 0
      secs = (left + 999) / 1000
      color = @state == :ready ? @col_run : warn_color(left)
    else
      secs = @count_over ? (-left) / 1000 : 0
      color = @col_over
    end
    color = @col_pause if @state == :paused || @state == :paused_over
    return if !force && secs == @shown_secs && color == @shown_color
    color_changed = color != @shown_color
    @shown_secs = secs
    @shown_color = color
    draw_digits(secs, color_changed)
    draw_ring(left, total, color, color_changed)
    @gfx.present
  end

  # The colour of the latest warning reached, or the running colour.
  def warn_color(left)
    color = @col_run
    i = 0
    while i < @warns.length
      color = @warns[i][:color] if left <= @warns[i][:ms]
      i += 1
    end
    color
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
    color = @state == :over || @state == :paused_over ? @col_over : COL_TEXT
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
