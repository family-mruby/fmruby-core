# See present_probe.app.toml: how far behind the display side an app gets.
class PresentProbeApp < FmrbApp
  # Full-area fills in a frame, one entry for each 4 s.
  LOADS = [1, 40, 1, 150]
  SECTION_MS = 4000
  X0 = 1
  Y0 = 11
  W = 238
  H = 160

  def on_create
    @section = 0
    @n = 0
    @hue = 0
    start_section
  end

  def start_section
    @t0 = Machine.board_millis
    @frames = 0
    @present_ms = 0
    @present_max = 0
  end

  def on_update
    load = LOADS[@section]
    return 33 if load.nil?
    i = 0
    while i < load
      @hue = (@hue + 1) & 0xFF
      @gfx.fill_rect(X0, Y0, W, H, @hue)
      i += 1
    end
    t = Machine.board_millis
    @gfx.present
    d = Machine.board_millis - t
    @frames += 1
    @present_ms += d
    @present_max = d if d > @present_max
    if t - @t0 >= SECTION_MS
      # The answer comes behind everything still queued.
      q = Machine.board_millis
      @gfx.get_pixel(X0, Y0)
      lag = Machine.board_millis - q
      Log.info "present_probe: fills=#{load} frames=#{@frames} in #{q - @t0} ms, present avg #{@present_ms / @frames} max #{@present_max} ms, behind #{lag} ms"
      @section += 1
      start_section
      Log.info "present_probe: end" if LOADS[@section].nil?
    end
    16
  end
end

PresentProbeApp.new.start
