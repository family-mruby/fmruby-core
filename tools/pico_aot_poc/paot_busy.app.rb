# Keeps the display path and PSRAM busy while paot_m0 measures.
class PaotBusyApp < FmrbApp
  def on_create
    @n = 0
  end

  def on_update
    @n += 1
    @gfx.fill_rect(0, 0, @gfx.area_width, @gfx.area_height, @n & 0xFF)
    @gfx.fill_circle(50 + @n % 200, 80, 40, (@n * 7) & 0xFF)
    @gfx.present
    5
  end
end
