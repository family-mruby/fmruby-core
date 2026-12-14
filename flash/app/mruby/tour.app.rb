# tour: hello plus a tour of the main functions, one page at a time --
# shapes, text (Japanese too), a picture, sprites, tiles, sound (notes, a
# tune and a voice), files, pointer and keys, and the system side (the app's
# information, clocks, memory, the clipboard).
# Every language has this same app with the same screen (the SDK's
# c/examples/tour is the C one, flash/app/c/tour.app.wasm here), so the
# languages can be compared line by line; the common specification is the
# SDK's docs/tour.md.
#
# After page 10 come four pages only this tour has (what the Ruby side has
# beyond the common boundary): Japanese text, the P5 layer's shapes and
# transforms, its blending and pixel readback, and pub/sub with a timer.
# They are reached by the arrows and the click.
#
#   click, arrows, 1-9, 0   change page
#   q                       quit
#   the page's own keys are listed at its bottom
#
# An ordinary FmrbApp app: the file defines the class, the runtime starts it.
# Loops are while loops (a block call is heavy on the device).

class TourApp < FmrbApp
  # The page is white and the palette is picked for contrast against it
  # (RGB332, RRRGGGBB). 0x01 would be the transparent key: not used.
  PAPER = 0xFF
  INK = 0x00
  INK_SUB = 0x49
  C_RED = 0xC0
  C_GREEN = 0x0C
  C_BLUE = 0x02
  C_ORANGE = 0xE8
  C_TEAL = 0x0F
  C_PANEL = 0xB6
  C_SKY = 0x9B
  Y0 = 14 # the top of a page's body

  CACHE = "/cache/app/tour/"
  PICTURE = "/usr/share/asterism/icon.png"
  SHEET_SRC = "/usr/share/sprites/test/tilesheet.png"
  TUNE_SRC = "/usr/share/music/korobeiniki.fmsq"
  VOICE = "/usr/share/sounds/voice/mahjong/default/pon.wav"
  DIR = "/home/tour"
  # konnichiwa ABC nihongo
  SAMPLE_JA = "こんにちは ABC 日本語"

  P_SHAPES = 0
  P_TEXT = 1
  P_IMAGE = 2
  P_SPRITES = 3
  P_TILES = 4
  P_SOUND = 5
  P_FILES = 6
  P_INPUT = 7
  P_SYSTEM = 8
  P_SYSTEM_PLUS = 9
  # pages only the mruby tour has
  P_JAPANESE = 10
  P_P5_SHAPES = 11
  P_P5_PIXELS = 12
  P_PUBSUB = 13
  N_COMMON = 10 # the pages of the common specification
  N_PAGES = 14
  PAGES = ["Shapes", "Text", "Image", "Sprites", "Tiles", "Sound", "Files", "Input",
           "System", "System+", "Japanese", "P5 shapes", "P5 pixels", "Pub/Sub"]
  KEYS = [
    "click, arrows, 1-9, 0: pages  q: quit",
    "T: font",
    "I: show / hide the picture",
    "H: hide / show one  P: pause",
    "arrows: pages  q: quit",
    "S B: notes  M: tune  V: voice  X: off",
    "W: append  D: delete count.txt",
    "drag: draw  type  BS: clear",
    "arrows: pages  q: quit",
    "C: clipboard  U: try UART2",
    "arrows: pages  q: quit",
    "arrows: pages  q: quit",
    "arrows: pages  q: quit",
    "R: run PubDemo  P: publish",
  ]
  SCALE = [262, 294, 330, 349, 392, 440, 494, 523]
  SPRITE_FILES = ["enemy1_a", "enemy1_b", "enemy2_a", "enemy2_b"]
  TILE_MAP = [
    "............",
    "........33..",
    "..0.1...22..",
    "444455554444",
  ]
  FONT_MODES = ["default font", "ja font", "mixed (ascii + ja)"]
  TUNE_STATES = ["stopped", "playing", "cannot load"]
  VOICE_STATES = ["-", "played", "not on this machine", "failed"]
  FILE_STATES = ["-", "appended", "deleted count.txt", "no count.txt"]
  TUNE_STOPPED = 0
  TUNE_PLAYING = 1
  TUNE_CANNOT_LOAD = 2
  MAX_POINTS = 256
  TOPIC = "demo" # the topic PubDemo publishes on
  PUBLISHER = "/app/demo/pub_demo.app.rb"
  BLACK_STAGE = 0x00

  def on_create
    @audio = FmrbAudio.new(self)
    @page = P_SHAPES
    @font_mode = 0
    @started = FmrbApp.uptime_ms
    @second = 0
    @blink = false
    @scale_i = -1
    @scale_at = 0
    @note_off_at = [0, 0]
    @img_tried = false
    @img = nil
    @img_shown = true
    @input = "-" # the last input
    # sprites
    @spr_tried = false
    @spr_ok = false
    @sprites = [0, 0, 0, 0]
    @sx = [0, 0, 0, 0]
    @sy = [0, 0, 0, 0]
    @dx = [2, -2, 3, -3]
    @dy = [1, 2, -1, -2]
    @step = 0
    @paused = false
    @hidden0 = false
    # tiles
    @sheet_tried = false
    @sheet = 0 # the sprite image, 0 for none
    # the tune and the voice
    @tune_loaded = false
    @tune = TUNE_STOPPED
    @voice = 0
    # files
    @file_last = 0
    # UART2 (U on page 10)
    @uart = "-"
    @uart_refuse = ""
    # input
    @pen = false
    @px = []
    @py = []
    @p_start = [] # the first point of a stroke
    @typed = ""
    # the pages after 10
    @p5 = nil
    @t = 0.0 # the P5 page's angle
    @masked = nil # the gradient picture and its masks, made once
    @masks = nil
    @sent = 0
    @received = nil
    @pub_pid = nil
    @timer_armed = false
    @ticks = 0
    subscribe(TOPIC)
    Log.info("tour: started on #{platform}")
    draw_page
  end

  def text(x, y, s, color)
    @gfx.draw_text(x, y, s, color, PAPER)
  end

  # A label and its value on one row.
  def row(x, vx, y, label, value)
    text(x, y, label, INK_SUB)
    text(vx, y, value, INK)
  end

  # ---- page 1: shapes

  # round to the nearest integer, halves away from zero
  def round_i(v)
    v >= 0 ? (v + 0.5).to_i : -((-v + 0.5).to_i)
  end

  # sin of an angle in degrees: folded into -90..90, then the Taylor series
  # to x^13 (the same small sine in every tour).
  def sin_deg(deg)
    d = deg % 360 # 0..359
    d -= 360 if d > 180 # -179..180
    if d > 90
      d = 180 - d
    elsif d < -90
      d = -180 - d
    end
    x = d * 3.141592653589793 / 180
    term = x
    sum = x
    n = 1
    while n <= 6
      term *= -x * x / ((2 * n) * (2 * n + 1))
      sum += term
      n += 1
    end
    sum
  end

  def cos_deg(deg)
    sin_deg(deg + 90)
  end

  def draw_shapes
    g = @gfx
    # left: the filled shapes, 57 x 25, 7 apart
    g.fill_rect(10, 22, 57, 25, C_BLUE)
    g.fill_round_rect(10, 54, 57, 25, 6, C_TEAL)
    g.fill_ellipse(38, 98, 28, 12, C_ORANGE)
    g.fill_triangle(10, 142, 66, 142, 38, 118, C_RED)
    # centre: concentric circles, 8 apart
    rings = [C_RED, C_ORANGE, C_TEAL, C_BLUE]
    i = 0
    while i < 4
      g.draw_circle(114, 82, (i + 1) * 8, rings[i])
      i += 1
    end
    g.fill_circle(114, 82, 3, C_RED)
    # right: a regular hexagon around (190, 82), r 32, pointing up
    cx = 190
    cy = 82
    r = 32
    vx = []
    vy = []
    k = 0
    while k < 6
      a = -90 + 60 * k
      vx << cx + round_i(r * cos_deg(a))
      vy << cy + round_i(r * sin_deg(a))
      k += 1
    end
    k = 0
    while k < 3
      g.draw_line(vx[k], vy[k], vx[k + 3], vy[k + 3], C_TEAL)
      k += 1
    end
    g.draw_circle(cx, cy, (r * cos_deg(30)).to_i - 1, C_ORANGE) # inside, 1 dot clear
    k = 0
    while k < 6
      j = (k + 1) % 6
      g.draw_line(vx[k], vy[k], vx[j], vy[j], C_BLUE)
      k += 1
    end
    g.fill_circle(cx, cy, 3, C_RED)
  end

  # ---- page 2: text

  def draw_text_page
    g = @gfx
    text(6, Y0 + 6, FONT_MODES[@font_mode], INK_SUB)
    if @font_mode == 0
      text(6, Y0 + 20, "ABC abc 123", C_BLUE)
    elsif @font_mode == 1
      g.set_font(:ja, 12)
      text(6, Y0 + 20, SAMPLE_JA, C_BLUE)
      g.set_font(:default)
    else
      g.draw_text_mixed(6, Y0 + 20, SAMPLE_JA, C_BLUE, PAPER)
    end
    sum = 0
    i = 1
    while i <= 10
      sum += i
      i += 1
    end
    rows = [
      "language #{FmrbApp.language}",
      "sum(1..10) = #{sum}",
      "2^16 = #{1 << 16}",
      "area #{g.area_width}x#{g.area_height}",
      # a Ruby app has no SDK: the interpreter's version stands in for it
      "mruby #{::MRUBY_VERSION}",
    ]
    i = 0
    while i < 5
      text(6, Y0 + 40 + i * 10, rows[i], INK)
      i += 1
    end
  end

  # ---- page 3: a picture

  def draw_image_page
    g = @gfx
    unless @img_tried
      @img_tried = true
      @img = g.create_image("#{CACHE}icon.png") if g.sync_file(PICTURE, dest: "#{CACHE}icon.png")
      Log.warn("tour: no picture from #{PICTURE}") unless @img
    end
    text(6, Y0 + 6, PICTURE, INK_SUB)
    img = @img
    unless img
      text(6, Y0 + 20, "no picture", C_RED)
      return
    end
    g.draw_image_raw(img[:id], 6, Y0 + 20, 2.0, 0.0) if @img_shown
    text(80, Y0 + 20, "id #{img[:id]}", INK)
    text(80, Y0 + 32, "#{img[:width]}x#{img[:height]} px, x2", INK)
    info = g.picture_info(PICTURE)
    f = "-"
    if info
      kind = info[:format] == 1 ? "PNG" : (info[:format] == 2 ? "BMP" : "?")
      f = "#{info[:bytes]} B, #{kind}"
    end
    text(80, Y0 + 44, f, INK)
  end

  # ---- page 4: sprites

  # Syncs a picture and reads it into a new sprite image: its id, 0 for none.
  def load_sprite(src, name, w, h)
    dest = "#{CACHE}#{name}"
    return 0 unless @gfx.sync_file(src, dest: dest)
    id = @gfx.create_sprite_image(w, h, 0x00, true)
    @gfx.load_sprite_image(id, dest)
    id
  rescue => e
    Log.warn("tour: #{e.message}")
    0
  end

  def setup_sprites
    @spr_tried = true
    imgs = []
    i = 0
    while i < 4
      name = SPRITE_FILES[i]
      id = load_sprite("/usr/share/sprites/shooter/#{name}.png", "#{name}.png", 16, 12)
      if id <= 0
        Log.warn("tour: no sprite #{name}")
        return
      end
      imgs << id
      i += 1
    end
    k = 0
    while k < 4
      @sx[k] = 16 + 52 * k
      @sy[k] = Y0 + 24 + 20 * k
      frames = k % 2 == 0 ? [imgs[0], imgs[1]] : [imgs[2], imgs[3]]
      sp = @gfx.create_sprite_instance(frames, @sx[k], @sy[k], k)
      if sp <= 0
        Log.warn("tour: cannot place a sprite")
        return
      end
      @sprites[k] = sp
      k += 1
    end
    @spr_ok = true
  end

  def show_sprites(on)
    return unless @spr_ok
    k = 0
    while k < 4
      @gfx.set_sprite_visible(@sprites[k], on && !(k == 0 && @hidden0))
      k += 1
    end
  end

  def sprite_status
    s = "step #{@step}#{@paused ? '  paused' : '  moving'}#{@hidden0 ? '  1: hidden  ' : '  1: shown  '}"
    text(6, Y0 + 124, s, INK)
  end

  def draw_sprites
    setup_sprites unless @spr_tried
    unless @spr_ok
      text(6, Y0 + 20, "no sprites", C_RED)
      return
    end
    text(6, Y0 + 4, "4 sprites, 2 frames each", INK_SUB)
    @gfx.draw_rect(6, Y0 + 16, 216, 104, INK_SUB)
    sprite_status
  end

  def step_sprites
    return if !@spr_ok || @paused
    k = 0
    while k < 4
      # move, and turn at an end of the field
      @sx[k] += @dx[k]
      if @sx[k] < 7
        @sx[k] = 7
        @dx[k] = -@dx[k]
      elsif @sx[k] > 205
        @sx[k] = 205
        @dx[k] = -@dx[k]
      end
      @sy[k] += @dy[k]
      if @sy[k] < Y0 + 17
        @sy[k] = Y0 + 17
        @dy[k] = -@dy[k]
      elsif @sy[k] > Y0 + 107
        @sy[k] = Y0 + 107
        @dy[k] = -@dy[k]
      end
      @gfx.move_sprite(@sprites[k], @sx[k], @sy[k])
      k += 1
    end
    @step += 1
    if @step % 4 == 0
      k = 0
      while k < 4
        @gfx.set_sprite_frame(@sprites[k], @step / 4 % 2)
        k += 1
      end
    end
    sprite_status
    @gfx.present
  end

  # ---- page 5: tiles

  # Tile i of the sheet (4 to a row) at (x, y).
  def tile(i, x, y)
    @gfx.draw_tile_raw(@sheet, 16 * (i % 4), 16 * (i / 4), 16, 16, x, y)
  end

  def draw_tiles
    g = @gfx
    unless @sheet_tried
      @sheet_tried = true
      @sheet = load_sprite(SHEET_SRC, "tiles.png", 64, 32)
      Log.warn("tour: no tiles from #{SHEET_SRC}") if @sheet <= 0
    end
    if @sheet <= 0
      text(6, Y0 + 20, "no tiles", C_RED)
      return
    end
    text(6, Y0 + 4, "draw_tile, x2: draw_tile_scaled", INK_SUB)
    g.fill_rect(6, Y0 + 16, 72, 36, C_PANEL)
    i = 0
    while i < 8
      tile(i, 8 + 18 * (i % 4), Y0 + 18 + 18 * (i / 4))
      i += 1
    end
    text(86, Y0 + 18, "tilesheet.png", INK)
    text(86, Y0 + 30, "64x32 px, 8 tiles", INK)
    text(86, Y0 + 42, "a 12x4 map below", INK)
    g.draw_tile_scaled_raw(@sheet, 0, 0, 16, 16, 192, Y0 + 16, 2, 0, 0, 0, 0)
    g.fill_rect(18, Y0 + 58, 192, 64, C_SKY)
    r = 0
    while r < 4
      line = TILE_MAP[r]
      c = 0
      while c < line.bytesize
        b = line.getbyte(c)
        tile(b - 48, 18 + 16 * c, Y0 + 58 + 16 * r) if b != 46 # 46 '.', 48 '0'
        c += 1
      end
      r += 1
    end
  end

  # ---- page 6: sound

  def draw_sound
    rows = ["S: a scale on pulse 1", "B: a beep on pulse 2", "M: korobeiniki (FMSQ) on / off",
            "V: a voice (WAV)", "X: stop it all", "",
            "tune   #{TUNE_STATES[@tune]}", "voice  #{VOICE_STATES[@voice]}"]
    i = 0
    while i < 8
      text(6, Y0 + 6 + i * 12, rows[i], INK)
      i += 1
    end
    text(6, Y0 + 114, "notes end by the clock", INK_SUB)
  end

  # A note sounds until it is switched off, so its end is booked by the
  # clock (frames stretch when drawing is slow).
  def note(ch, freq, ms, volume)
    @audio.note_on_raw(ch, freq, volume, 2, 0)
    @note_off_at[ch] = FmrbApp.uptime_ms + ms
  end

  def silence
    ch = 0
    while ch < 2
      @audio.note_off(ch)
      @note_off_at[ch] = 0
      ch += 1
    end
    @scale_i = -1
  end

  def tick_sound(now)
    ch = 0
    while ch < 2
      if @note_off_at[ch] != 0 && @note_off_at[ch] <= now
        @audio.note_off(ch)
        @note_off_at[ch] = 0
      end
      ch += 1
    end
    return unless @scale_i >= 0 && now >= @scale_at
    if @scale_i >= SCALE.size
      @scale_i = -1
      return
    end
    note(0, SCALE[@scale_i], 150, 12)
    @scale_i += 1
    @scale_at = now + 200
  end

  # the tune and the voice

  def stop_tune
    return unless @tune == TUNE_PLAYING
    @audio.stop
    @tune = TUNE_STOPPED
  end

  def toggle_tune
    if @tune == TUNE_PLAYING
      stop_tune
      return
    end
    unless @tune_loaded
      begin
        @tune_loaded = @gfx.sync_file(TUNE_SRC, dest: "#{CACHE}tune.fmsq")
        @audio.load_fmsq_file(0, "#{CACHE}tune.fmsq") if @tune_loaded
      rescue => e
        Log.warn("tour: #{e.message}")
        @tune_loaded = false
      end
      unless @tune_loaded
        Log.warn("tour: cannot load #{TUNE_SRC}")
        @tune = TUNE_CANNOT_LOAD
        return
      end
    end
    @audio.play_slot_raw(0, FmrbAudio::MAIN)
    @tune = TUNE_PLAYING
  end

  def play_voice
    @voice = @audio.play_wav(VOICE) ? 1 : 2
  rescue
    @voice = 3
  end

  # ---- page 7: files

  def setup_files
    FmrbFile.mkdir(DIR)
    FmrbFile.write("#{DIR}/hello.txt", "hello from the tour")
  end

  def clean_files
    FmrbFile.delete("#{DIR}/count.txt")
    FmrbFile.delete("#{DIR}/hello.txt")
    FmrbFile.delete(DIR)
  end

  def draw_files
    labels = ["dir", "wrote", "read", "count", "list", "free", "last"]
    size = FmrbFile.size("#{DIR}/hello.txt")
    hello = FmrbFile.read("#{DIR}/hello.txt")
    count = FmrbFile.read("#{DIR}/count.txt") || ""
    lines = 0
    i = 0
    while i < count.bytesize
      lines += 1 if count.getbyte(i) == 10
      i += 1
    end
    names = FmrbFile.list(DIR) || []
    free = FmrbFile.free_bytes(DIR)
    v = [
      "#{DIR}/",
      size ? "hello.txt, #{size} B" : "-",
      hello || "-",
      "#{lines} lines",
      names.join(" "),
      free ? "#{free / 1024} KB" : "-",
      FILE_STATES[@file_last],
    ]
    i = 0
    while i < 7
      row(6, 58, Y0 + 6 + i * 11, labels[i], v[i])
      i += 1
    end
    text(6, Y0 + 86, "all removed when you leave the page", INK_SUB)
  end

  def file_key(sc)
    if sc == 0x1A # W
      FmrbFile.append("#{DIR}/count.txt", "w\n")
      @file_last = 1
    elsif sc == 0x07 # D
      @file_last = FmrbFile.delete("#{DIR}/count.txt") ? 2 : 3
    end
  end

  # ---- page 8: input

  def in_pad?(x, y)
    x > 6 && x < 221 && y > Y0 + 16 && y < Y0 + 99
  end

  def clamp(v, lo, hi)
    v < lo ? lo : (v > hi ? hi : v)
  end

  def draw_input
    g = @gfx
    text(6, Y0 + 4, "drag inside the box to draw", INK_SUB)
    g.draw_rect(6, Y0 + 16, 216, 84, INK_SUB)
    i = 0
    n = @px.size
    while i < n
      if @p_start[i]
        g.set_pixel(@px[i], @py[i], C_BLUE)
      else
        g.draw_line(@px[i - 1], @py[i - 1], @px[i], @py[i], C_BLUE)
      end
      i += 1
    end
    row(6, 42, Y0 + 106, "typed", @typed)
    row(6, 42, Y0 + 118, "last", @input)
  end

  # Keeps a point of the stroke (the first one starts it) and draws the line
  # to it.
  def add_point(x, y, start)
    return if @px.size >= MAX_POINTS
    x = clamp(x, 7, 220)
    y = clamp(y, Y0 + 17, Y0 + 98)
    @px << x
    @py << y
    @p_start << start
    if start
      @gfx.set_pixel(x, y, C_BLUE)
    else
      @gfx.draw_line(@px[-2], @py[-2], x, y, C_BLUE)
    end
    @gfx.present
  end

  def type_char(c)
    t = "#{@typed}#{c.chr}"
    t = t[t.size - 30, 30] if t.size > 30 # keep the last 30
    @typed = t
  end

  # ---- page 9: the system side

  def draw_system
    labels = ["name", "pid", "platform", "language", "uptime", "clock", "memory", "toml"]
    c = FmrbApp.wallclock
    m = FmrbApp.sys_pool_info
    # the .app.toml next to the .app.rb this app was started from
    path = FmrbApp.script_path
    dot = path.rindex(".")
    size = dot && dot > 0 ? FmrbFile.size("#{path[0, dot]}.toml") : nil
    v = [
      name,
      FmrbApp.pid.to_s,
      platform.to_s,
      FmrbApp.language,
      "#{(FmrbApp.uptime_ms - @started) / 1000} s",
      c ? format("%02d:%02d:%02d", c[:hour], c[:minute], c[:second]) : "-",
      "#{(m ? m[:free] : 0) / 1024} KB free",
      size ? "#{size} B" : "-",
    ]
    i = 0
    while i < 8
      row(6, 86, Y0 + 6 + i * 11, labels[i], v[i])
      i += 1
    end
    @gfx.fill_circle(@gfx.area_width - 10, Y0 + 8, 3, C_GREEN) if @blink
  end

  # ---- page 10: the clipboard, the clock, the app's wasm numbers

  def sys_y(i)
    Y0 + 6 + i * 11
  end

  # Why FmrbUart.open did not open, in a few words (its answer: the low byte
  # is the reason, the next one the pin, 1 TX or 2 RX). The same words as
  # the SDK's thin layer.
  def uart_refusal(r)
    pin = (r >> 8) == 1 ? "TX" : "RX"
    case r & 255
    when 0 then "opened"
    when 1 then "no such UART on this board"
    when 2 then "#{pin} pin does not exist on this board"
    when 3 then "give a TX pin, an RX pin or both"
    when 4 then "TX and RX are the same pin"
    when 5 then "baudrate must be from 300 to 5000000"
    when 6 then "invalid format (data bits 5-8, stop bits 1 or 2, parity 0-2)"
    when 7 then "rx buffer size must be a power of two from 16 to 16384"
    when 8 then "the UART is used by the system"
    when 9 then "the UART is in use by another app"
    when 10
      (r >> 8) == 0 ? "the UART is used by the MIDI serial output" : "#{pin} pin is used by the MIDI serial output"
    when 11 then "#{pin} pin is used by the system"
    when 12 then "#{pin} pin is input only"
    when 13 then "#{pin} pin is in use by another app or driver"
    when 15 then "not available in this environment"
    else "the UART could not be opened"
    end
  end

  def draw_system_plus
    g = @gfx
    clip = FmrbApp.clipboard_raw(20)
    nl = clip.index("\n")
    clip = clip[0, nl] if nl
    text(6, sys_y(0), "clipboard", INK_SUB)
    if clip.empty?
      text(70, sys_y(0), "(empty)", INK)
    else
      g.draw_text_mixed(70, sys_y(0), clip, INK, PAPER)
    end
    row(6, 70, sys_y(1), "changes", FmrbApp.clipboard_gen.to_s)
    text(6, sys_y(2), "wallclock", INK_SUB)
    text(70, sys_y(2), "-", INK) unless g.draw_wallclock(70, sys_y(2), INK, PAPER)
    labels = ["memory", "binary", "hooks", "last hook", "wasm apps", "frames"]
    v = ["-", "-", "-", "-", "-", "-"]
    # a Ruby app is not a wasm one: its own wasm numbers answer none
    a = FmrbApp.wasm_app_stats(FmrbApp.pid)
    if a
      v[0] = "#{a[:pages]} pages, max #{a[:max_pages]}"
      v[1] = "#{a[:binary_size]} B"
      v[2] = "#{a[:calls]} calls"
      v[3] = "#{a[:hook_us]} us, max #{a[:hook_max_us]}"
    end
    w = FmrbApp.wasm_stats
    v[4] = "#{w[:apps]}, pool #{w[:pool_used] / 1024} KB" if w
    gs = FmrbApp.gfx_stats
    v[5] = gs[:presents].to_s if gs
    i = 0
    while i < 6
      row(6, 70, sys_y(i + 3), labels[i], v[i])
      i += 1
    end
    units = []
    mask = FmrbUart.unit_mask
    u = 0
    while u < 10
      units << u.to_s if mask & (1 << u) != 0
      u += 1
    end
    row(6, 70, sys_y(9), "uart units", units.empty? ? "none" : units.join(" "))
    row(6, 70, sys_y(10), "UART2", @uart)
    text(6, sys_y(11), @uart_refuse, INK_SUB) if @uart == "refused"
  end

  # Opens UART2 on pins 47 (TX) and 48 (RX), sends a line and reads it back
  # (the sim's UART is a loopback), then closes it; when it does not open,
  # the reason is kept to be shown.
  def try_uart
    r = FmrbUart.open(2, 47, 48, 115200, 8, 1, 0, 4096)
    if r != 0
      @uart = "refused"
      @uart_refuse = uart_refusal(r)
    else
      FmrbUart.write(2, "tour\n")
      line = FmrbUart.read_line(2)
      @uart = line == "tour\n" ? "echo tour" : "sent, no echo"
      FmrbUart.close(2)
    end
    Log.info("tour: UART2 #{@uart}")
  end

  # ---- page 11 (mruby only): Japanese text

  # The two Japanese fonts, one of them drawing ASCII as well, ASCII and
  # Japanese mixed in one call, and a font at twice its size.
  def draw_japanese
    g = @gfx
    text(6, Y0 + 2, "set_font(:ja, 8) and (:ja, 12)", INK_SUB)
    g.set_font(:ja, 8)
    text(6, Y0 + 14, "8px: こんにちは、世界！ ABC 123", INK)
    g.set_font(:ja, 12)
    text(6, Y0 + 26, "12px: ひらがなカタカナ漢字", C_TEAL)
    g.set_font(:default)
    text(6, Y0 + 46, "the ja font draws ASCII too", INK_SUB)
    g.set_font(:ja, 8)
    text(6, Y0 + 58, "Score: 1234 点  残り 60秒", C_RED)
    g.set_font(:default)
    text(6, Y0 + 74, "draw_text(mixed: true)", INK_SUB)
    g.draw_text(6, Y0 + 86, "puts 'こんにちは' ＡＢＣ", C_GREEN, PAPER, mixed: true)
    text(6, Y0 + 102, "set_text_size(2)", INK_SUB)
    g.set_font(:ja, 8)
    g.set_text_size(2)
    text(6, Y0 + 114, "x2: あいう漢字", C_ORANGE)
    g.set_text_size(1)
    g.set_font(:default)
  end

  # ---- page 12 (mruby only): P5 shapes and transforms

  def p5
    @p5 ||= P5.new(@gfx)
  end

  # The P5 layer keeps a fill, a stroke and a matrix, as Processing does; its
  # origin here is the top of the page's body.
  def draw_p5_shapes
    q = p5
    q.reset_matrix
    q.translate(0, Y0)
    text(6, Y0 + 2, "rect circle ellipse triangle", INK_SUB)
    q.fill(C_RED); q.stroke(INK); q.stroke_weight(1)
    q.rect(6, 12, 44, 28)
    q.fill(C_ORANGE); q.no_stroke
    q.circle(76, 26, 14)
    q.no_fill; q.stroke(C_TEAL); q.stroke_weight(2)
    q.ellipse(126, 26, 22, 12)
    q.fill(C_GREEN); q.stroke(INK); q.stroke_weight(1)
    q.triangle(160, 40, 190, 12, 220, 40)
    text(6, Y0 + 46, "rotate / scale", INK_SUB)
    q.push_matrix
    q.translate(46, 84)
    q.rotate(@t)
    q.fill(C_TEAL); q.stroke(INK)
    q.rect(-24, -14, 48, 28)
    q.pop_matrix
    q.push_matrix
    q.translate(116, 84)
    q.scale(1.0 + Math.sin(@t) * 0.5, 1.0)
    q.fill(C_ORANGE); q.no_stroke
    q.circle(0, 0, 14)
    q.pop_matrix
    text(150, Y0 + 46, "bezier/curve", INK_SUB)
    q.no_fill
    q.stroke(C_GREEN); q.stroke_weight(2)
    q.bezier(150, 130, 160, 60, 210, 140, 222, 64)
    q.stroke(C_BLUE); q.stroke_weight(1)
    q.curve(140, 140, 152, 80, 222, 110, 230, 60)
    q.reset_matrix
  end

  # ---- page 13 (mruby only): P5 blending, pixel readback, masks

  # A 1bpp mask, MSB first, 1 for a drawn pixel: a circle, or a five pointed
  # star (radius against angle).
  def make_mask(size, star)
    row_bytes = (size + 7) / 8
    buf = "\x00" * (row_bytes * size)
    c = size / 2
    rmax = size / 2 - 1
    y = 0
    while y < size
      dy = y - c
      x = 0
      while x < size
        dx = x - c
        d = Math.sqrt(dx * dx + dy * dy)
        lim = star ? rmax * (0.55 + 0.45 * Math.cos(5 * Math.atan2(dy, dx))) : c
        if d <= lim
          i = y * row_bytes + (x >> 3)
          buf.setbyte(i, buf.getbyte(i) | (0x80 >> (x & 7)))
        end
        x += 1
      end
      y += 1
    end
    buf
  end

  # A 48 x 48 picture drawn from Ruby (a gradient in 6 x 6 blocks), and the
  # masks it is cut with; made the first time the page is shown.
  def setup_masks
    img = SpriteImage.new(@gfx, width: 48, height: 48)
    img.set_target
    by = 0
    while by < 8
      bx = 0
      while bx < 8
        @gfx.fill_rect(bx * 6, by * 6, 6, 6, (by << 5) | (bx << 2) | 0x02)
        bx += 1
      end
      by += 1
    end
    img.reset_target
    @masked = img
    @masks = [@gfx.create_mask(48, 48, make_mask(48, false)),
              @gfx.create_mask(48, 48, make_mask(48, true)),
              @gfx.create_mask(32, 32, make_mask(32, false))]
  end

  def draw_p5_pixels
    q = p5
    q.reset_matrix
    q.no_stroke
    text(6, Y0 + 2, "blend_mode(ADD)", INK_SUB)
    # ADD saturates against white, so it adds onto a black stage
    q.fill(BLACK_STAGE)
    q.rect(6, Y0 + 12, 100, 60)
    # full red and full blue, so the sum (magenta) shows
    q.fill(P5::RED)
    q.rect(12, Y0 + 16, 52, 34)
    q.blend_mode(P5::ADD)
    q.fill(P5::BLUE)
    q.rect(40, Y0 + 32, 56, 34)
    q.blend_mode(P5::REPLACE)
    text(116, Y0 + 2, "get_pixel", INK_SUB)
    colors = [C_RED, C_GREEN, C_TEAL]
    i = 0
    while i < 3
      y = Y0 + 14 + i * 18
      q.fill(colors[i])
      q.rect(116, y, 16, 12)
      # a synchronous read: the queued draws are flushed on its way
      v = @gfx.get_pixel(124, y + 6)
      text(138, y + 2, format("0x%02X -> 0x%02X", colors[i], v), INK)
      i += 1
    end
    text(6, Y0 + 78, "draw_image_masked: circle, star", INK_SUB)
    setup_masks unless @masked
    @gfx.fill_rect(0, Y0 + 88, @gfx.area_width, 50, C_PANEL)
    id = @masked.id
    @gfx.draw_image_masked(id, @masks[0], x: 20, y: Y0 + 89)
    @gfx.draw_image_masked(id, @masks[1], x: 90, y: Y0 + 89)
    @gfx.draw_image_masked(id, @masks[2], x: 170, y: Y0 + 97)
  end

  # ---- page 14 (mruby only): pub/sub and a timer

  def draw_pubsub
    got = @received
    labels = ["topic", "published", "received", "from", "PubDemo", "timer"]
    v = [
      TOPIC,
      @sent.to_s,
      got ? got["n"].to_s : "-",
      got ? got["msg"].to_s : "-",
      @pub_pid ? "pid #{@pub_pid}" : "-",
      "#{@ticks} ticks",
    ]
    i = 0
    while i < 6
      row(6, 76, Y0 + 6 + i * 11, labels[i], v[i])
      i += 1
    end
    # the kernel does not hand a message back to the app that published it
    text(6, Y0 + 76, "P goes to the other subscribers;", INK_SUB)
    text(6, Y0 + 87, "PubDemo's button comes here", INK_SUB)
    @gfx.fill_circle(@gfx.area_width - 10, Y0 + 8, 3, C_GREEN) if @ticks % 2 == 1
  end

  def pubsub_key(sc)
    if sc == 0x15 # R
      # an app cannot start another one: the kernel is asked to (and stops
      # the one an earlier request started); the pid comes to on_control
      request_run(PUBLISHER, @pub_pid)
    elsif sc == 0x13 # P
      @sent += 1
      publish(TOPIC, { "msg" => "tour", "n" => @sent })
    end
  end

  # A one-shot timer; its callback arms the next one while the page is shown.
  def arm_timer
    return if @timer_armed
    @timer_armed = true
    set_timer(500) { timer_tick }
  end

  def timer_tick
    @timer_armed = false
    return unless @page == P_PUBSUB
    @ticks += 1
    draw_page
    arm_timer
  end

  def on_control(msg)
    if msg["cmd"] == "topic_data" && msg["topic"] == TOPIC
      @received = msg["data"]
      draw_page if @page == P_PUBSUB
    elsif msg["cmd"] == "run_result"
      @pub_pid = msg["pid"]
      draw_page if @page == P_PUBSUB
    end
  end

  # ---- the page frame

  def draw_page
    g = @gfx
    w = g.area_width
    h = g.area_height
    g.fill_rect(0, 0, w, h, PAPER)
    if @page < N_COMMON
      text(4, 2, "#{@page + 1}/10 #{PAGES[@page]}", INK)
    else
      text(4, 2, "#{@page + 1} #{PAGES[@page]} (mruby only)", INK)
    end
    case @page
    when P_SHAPES then draw_shapes
    when P_TEXT then draw_text_page
    when P_IMAGE then draw_image_page
    when P_SPRITES then draw_sprites
    when P_TILES then draw_tiles
    when P_SOUND then draw_sound
    when P_FILES then draw_files
    when P_INPUT then draw_input
    when P_SYSTEM then draw_system
    when P_SYSTEM_PLUS then draw_system_plus
    when P_JAPANESE then draw_japanese
    when P_P5_SHAPES then draw_p5_shapes
    when P_P5_PIXELS then draw_p5_pixels
    else draw_pubsub
    end
    text(4, h - 10, KEYS[@page], INK_SUB)
    g.present
  end

  # Leaves the page shown, then enters p.
  def set_page(p)
    if @page == P_SPRITES
      show_sprites(false)
    elsif @page == P_SOUND
      stop_tune
    elsif @page == P_FILES
      clean_files
    end
    @page = p
    Log.info("tour: page #{PAGES[p]}")
    if p == P_SPRITES
      show_sprites(true)
    elsif p == P_FILES
      setup_files
      @file_last = 0
    elsif p == P_PUBSUB
      arm_timer
    end
    draw_page
  end

  # ---- the hooks

  def on_destroy
    unsubscribe(TOPIC)
    @audio.note_off(0)
    @audio.note_off(1)
    @audio.stop
    clean_files
    # FmrbApp#destroy releases @gfx before it calls on_destroy: the picture
    # and the sprites then go with the app's canvas.
    if @gfx
      @gfx.delete_image(@img[:id]) if @img
      @gfx.delete_all_sprites
    end
    Log.info("tour: bye")
  end

  def on_update
    now = FmrbApp.uptime_ms
    tick_sound(now)
    b = (now - @started) / 500 % 2 == 0
    if b != @blink
      @blink = b
      draw_page if @page == P_SYSTEM
    end
    step_sprites if @page == P_SPRITES
    if now / 1000 != @second
      @second = now / 1000
      draw_page if @page == P_SYSTEM_PLUS
    end
    if @page == P_P5_SHAPES
      @t += 0.15
      draw_page
    end
    100
  end

  def key(ev)
    sc = ev[:scancode]
    ch = ev[:character]
    if ch == 0x71 # q
      stop
      return
    end
    if sc == 0x4F # right
      set_page((@page + 1) % N_PAGES)
      return
    end
    if sc == 0x50 # left
      set_page((@page + N_PAGES - 1) % N_PAGES)
      return
    end
    if sc >= 0x1E && sc <= 0x26 # 1-9
      set_page(sc - 0x1E)
      return
    end
    if sc == 0x27 # 0
      set_page(9)
      return
    end
    case @page
    when P_TEXT
      @font_mode = (@font_mode + 1) % 3 if sc == 0x17 # T
    when P_IMAGE
      @img_shown = !@img_shown if sc == 0x0C # I
    when P_SPRITES
      if sc == 0x0B && @spr_ok # H
        @hidden0 = !@hidden0
        @gfx.set_sprite_visible(@sprites[0], !@hidden0)
      elsif sc == 0x13 # P
        @paused = !@paused
      end
    when P_SOUND
      if sc == 0x16 # S
        @scale_i = 0
        @scale_at = FmrbApp.uptime_ms
      elsif sc == 0x05 # B
        note(1, 988, 90, 14)
      elsif sc == 0x10 # M
        toggle_tune
      elsif sc == 0x19 # V
        play_voice
      elsif sc == 0x1B # X
        silence
        stop_tune
      end
    when P_FILES
      file_key(sc)
    when P_INPUT
      if sc == 0x2A # backspace
        @typed = ""
        @px = []
        @py = []
        @p_start = []
      elsif ch >= 0x20 && ch < 0x7F
        type_char(ch)
      end
    when P_SYSTEM_PLUS
      if sc == 0x06 # C
        FmrbApp.set_clipboard("copied by the tour")
      elsif sc == 0x18 # U
        try_uart
      end
    when P_PUBSUB
      pubsub_key(sc)
    end
    draw_page
  end

  def on_event(ev)
    case ev[:type]
    when :mouse_down
      if ev[:button] == 1 && @page == P_INPUT && in_pad?(ev[:x], ev[:y])
        @pen = true
        add_point(ev[:x], ev[:y], true)
      end
    when :mouse_move
      add_point(ev[:x], ev[:y], false) if @pen
    when :mouse_up
      return unless ev[:button] == 1
      @input = "click #{ev[:x]},#{ev[:y]}"
      if @pen
        @pen = false
        draw_page
        return
      end
      set_page((@page + 1) % N_PAGES)
    when :key_down
      ch = ev[:character]
      @input = ch > 0x20 && ch < 0x7F ? "key #{ch.chr}" : "key code #{ev[:keycode]}"
      key(ev)
    end
  end
end
