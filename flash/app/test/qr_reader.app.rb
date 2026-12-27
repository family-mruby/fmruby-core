# Reads the QR codes of a gray picture (PGM, P5) with the gem quirc, a C
# library that was added after the firmware (doc/native_lib/plan.md).
# Open chooses a picture; it starts with a sample.
class QrReader < FmrbApp
  TOP = 20
  LINES = 3
  LINE_H = 13
  SAMPLE = "/app/test/qr_reader/sample.pgm"

  def on_create
    @gfx.set_font(:ja, 12)
    @ja = FmrbApp.language == "ja"
    @ui = FmrbUI.new(self)
    @ui.button(:open, 4, 3, 50, 14, @ja ? "開く" : "Open")
    @ui.label(:status, 60, 3, @user_area_width - 64, 14, "")
    @codes = []
    @texts = []
    begin
      require "quirc"
      @ready = true
    rescue ::LoadError, StandardError => e
      Log.error("QrReader: #{e.message}")
    end
    @ready ? read_picture(SAMPLE) : show_guide
  end

  def show_guide
    if @ja
      @texts = ["gem の quirc がありません。", "quirc-<版> のディレクトリを SD の",
                "/lib/ruby/gems か本体の", "/home/lib/ruby/gems へ写してください。"]
    else
      @texts = ["The gem quirc is not here. Copy its", "directory quirc-VERSION to the SD card's",
                "/lib/ruby/gems, or to the board's", "/home/lib/ruby/gems."]
    end
    draw_all
  end

  def on_event(ev)
    if @ui.handle(ev) == :open
      request_file_select("open", types: ["pgm"])
    end
    @ui.flush
  end

  def on_control(msg)
    return unless msg["cmd"] == "file_selected"
    path = msg["path"]
    read_picture(path) if @ready && path.is_a?(String) && path.size > 0
  end

  def on_resume
    draw_all
  end

  def read_picture(path)
    gray = load_pgm(path)
    started = Machine.board_millis
    @codes = ::Quirc.decode(gray, @w, @h)
    ms = Machine.board_millis - started
    @texts = @codes.map { |c| c.text }
    make_view(gray)
    @ui.set_text(:status, "#{File.basename(path)} #{@w}x#{@h}: #{@codes.size} (#{ms} ms)")
  rescue StandardError => e
    Log.error("QrReader: #{path}: #{e.message}")
    @view = nil
    @codes = []
    @texts = [e.message]
    @ui.set_text(:status, File.basename(path))
  ensure
    draw_all
  end

  # Sets @w and @h; the bytes of the picture
  def load_pgm(path)
    data = File.open(path, "r") { |f| f.read }
    raise "not a PGM (P5) picture" unless data && data.byteslice(0, 2) == "P5"
    at = 2
    numbers = []
    while numbers.size < 3
      c = data.getbyte(at)
      raise "not a PGM (P5) picture" unless c
      if c == 0x23                    # a comment, to the end of its line
        at += 1 while data.getbyte(at) && data.getbyte(at) != 10
      elsif c >= 48 && c <= 57
        n = 0
        while (c = data.getbyte(at)) && c >= 48 && c <= 57
          n = n * 10 + c - 48
          at += 1
        end
        numbers << n
        next
      end
      at += 1
    end
    raise "only 8-bit pictures" unless numbers[2] == 255
    @w = numbers[0]
    @h = numbers[1]
    data.byteslice(at + 1, @w * @h)
  end

  # A copy that fits, in the display's colors
  def make_view(gray)
    room_h = @user_area_height - TOP - LINES * LINE_H - 2
    step = 1
    step += 1 while @w / step > @user_area_width - 8 || @h / step > room_h
    @step = step
    @vw = @w / step
    @vh = @h / step
    colors = []
    i = 0
    while i < 256
      c = (i & 0xE0) | ((i & 0xE0) >> 3) | (i >> 6)
      colors << c
      i += 1
    end
    pixels = "\0" * (@vw * @vh)
    to = 0
    y = 0
    while y < @vh
      from = y * step * @w
      x = 0
      while x < @vw
        pixels.setbyte(to, colors[gray.getbyte(from)])
        to += 1
        from += step
        x += 1
      end
      y += 1
    end
    @view = @gfx.put_picture("view", @vw, @vh, pixels)
  end

  def draw_all
    clear_user_area
    y = TOP
    if @view
      left = (@user_area_width - @vw) / 2
      @gfx.draw_picture("view", left, TOP)
      @codes.each { |c| draw_corners(c.corners, left, TOP) }
      y += @vh + 2
    end
    @texts.each do |t|
      @gfx.draw_text(4, y, @gfx.fit_text(t, @user_area_width - 8, ".."), theme_fg)
      y += LINE_H
    end
    @ui.invalidate_all
    @ui.flush
  end

  def draw_corners(corners, left, top)
    i = 0
    while i < 4
      a = corners[i]
      b = corners[(i + 1) & 3]
      @gfx.draw_line(left + a[0] / @step, top + a[1] / @step, left + b[0] / @step, top + b[1] / @step, FmrbGfx::RED)
      i += 1
    end
  end
end
