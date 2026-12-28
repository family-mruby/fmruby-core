# The Tab5's camera (doc/camera/plan.md): what it sees, and a button (or
# Space) that saves it as a BMP file in /home.
class CameraApp < FmrbApp
  TOP = 19

  def on_create
    @gfx.set_font(:ja, 12)
    @ja = FmrbApp.language == "ja"
    @ui = FmrbUI.new(self)
    @ui.button(:shoot, 4, 3, 50, 14, @ja ? "保存" : "Save")
    @ui.label(:status, 60, 3, @user_area_width - 64, 14, "")
    @w = @user_area_width > 320 ? 320 : @user_area_width
    @h = @w * 9 / 16
    @left = (@user_area_width - @w) / 2
    @count = 0
    @shown = Machine.board_millis
    clear_user_area
    @ui.flush
    open_camera
  end

  def open_camera
    unless Object.const_defined?(:Camera)
      return say(@ja ? "この機種にはカメラがありません" : "This machine has no camera")
    end
    @cam = ::Camera.open(@w, @h)
  rescue StandardError => e
    Log.error("CameraApp: #{e.message}")
    say(e.message)
  end

  def say(text)
    @ui.set_text(:status, text)
    @ui.flush
  end

  def on_update
    return 500 unless @cam
    @gfx.put_picture("view", @w, @h, @cam.capture(:rgb332))
    @gfx.draw_picture("view", @left, TOP)
    @gfx.present
    count_pictures
    15
  rescue StandardError => e
    Log.error("CameraApp: #{e.message}")
    @cam.close
    @cam = nil
    say(e.message)
    500
  end

  def count_pictures
    @count += 1
    ms = Machine.board_millis - @shown
    return if ms < 2000
    @ui.set_text(:status, "#{@count * 10000 / ms / 10.0} /s") unless @saved
    @ui.flush
    @saved = false
    @count = 0
    @shown = Machine.board_millis
  end

  def on_event(ev)
    save if @ui.handle(ev) == :shoot || (ev[:type] == :key_down && ev[:scancode] == FmrbConst::KEY_SPACE)
    @ui.flush
  end

  def save
    return unless @cam
    n = 1
    n += 1 while File.exist?("/home/photo_#{n}.bmp")
    path = "/home/photo_#{n}.bmp"
    @cam.save(path)
    @saved = true
    say(path)
  rescue StandardError => e
    say(e.message)
  end

  def on_destroy
    @cam.close if @cam
  end
end
