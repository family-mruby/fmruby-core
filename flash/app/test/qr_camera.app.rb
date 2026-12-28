# Reads QR codes that are held in front of the Tab5's camera (doc/camera/
# plan.md) with the gem quirc, a C library that was added after the firmware
# (doc/native_lib/plan.md). One picture is both shown and read.
class QrCamera < FmrbApp
  LINE_H = 13

  def on_create
    @gfx.set_font(:ja, 12)
    @ja = FmrbApp.language == "ja"
    @w = @user_area_width > 320 ? 320 : @user_area_width
    @h = @w * 9 / 16
    @left = (@user_area_width - @w) / 2
    @text = nil
    clear_user_area
    message(@ja ? "カメラを開いています" : "Opening the camera")
    start_camera
  end

  def start_camera
    begin
      require "quirc"
    rescue ::LoadError, StandardError => e
      Log.error("QrCamera: #{e.message}")
      return message(@ja ? "Shell で gem install quirc と打つと使えます" : "Type gem install quirc in the Shell first")
    end
    unless Object.const_defined?(:Camera)
      return message(@ja ? "この機種にはカメラがありません" : "This machine has no camera")
    end
    @cam = ::Camera.open(@w, @h)
    message(@ja ? "QR コードをかざしてください" : "Hold a QR code to the camera")
  rescue StandardError => e
    failed(e)
  end

  def failed(e)
    Log.error("QrCamera: #{e.message}")
    @cam.close if @cam
    @cam = nil
    message(e.message)
  end

  # The line under the picture
  def message(text)
    @gfx.fill_rect(0, @h, @user_area_width, @user_area_height - @h, theme_bg)
    @gfx.draw_text(4, @h + 3, @gfx.fit_text(text, @user_area_width - 8, ".."), theme_fg)
    @gfx.present
  end

  def on_update
    return 500 unless @cam
    gray = @cam.capture(:gray)
    codes = ::Quirc.decode(gray, @w, @h)
    @gfx.put_picture("view", @w, @h, @cam.pixels(:rgb332))
    @gfx.draw_picture("view", @left, 0)
    codes.each { |c| draw_corners(c.corners) }
    code = codes.find { |c| c.text && c.text.size > 0 }
    if code && code.text != @text
      @text = code.text
      Log.info("QrCamera: read #{@text.bytesize} bytes")
      message(@text)
    else
      @gfx.present
    end
    15
  rescue StandardError => e
    failed(e)
    500
  end

  # A corner may be outside the picture (it is worked out, not seen). It is
  # taken to the edge: what is drawn beyond, the next picture does not cover.
  def draw_corners(corners)
    i = 0
    while i < 4
      a = corners[i]
      b = corners[(i + 1) & 3]
      @gfx.draw_line(@left + inside(a[0], @w), inside(a[1], @h), @left + inside(b[0], @w), inside(b[1], @h), FmrbGfx::RED)
      i += 1
    end
  end

  def inside(v, size)
    return 0 if v < 0
    v < size ? v : size - 1
  end

  def on_resume
    clear_user_area
    message(@text || "")
  end

  def on_destroy
    @cam.close if @cam
  end
end
