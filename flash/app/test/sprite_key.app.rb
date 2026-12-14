# See sprite_key.app.toml: one sprite per colour key, over white.
class SpriteKeyApp < FmrbApp
  KEYS = [0x00, 0x01, 0x49]
  BAND = 16
  H = 12

  def on_create
    clear_user_area(FmrbGfx::WHITE)
    w = BAND * KEYS.length
    pixels = String.new
    y = 0
    while y < H
      b = 0
      while b < KEYS.length
        pixels << (KEYS[b].chr * BAND)
        b += 1
      end
      y += 1
    end
    @imgs = []
    @sprs = []
    i = 0
    while i < KEYS.length
      img = SpriteImage.new(@gfx, width: w, height: H, transparent_color: KEYS[i], use_transparent: true)
      img.write_pixels(pixels)
      @imgs << img
      y0 = 8 + i * 24
      @gfx.draw_text(4, y0 + 2, format("key 0x%02X", KEYS[i]), FmrbGfx::BLACK)
      @sprs << SpriteInstance.new(@gfx, img, x: 80, y: y0)
      i += 1
    end
    # A PNG whose middle band is see-through (loads as 0x01), keyed 0x01:
    # black, white, red.
    png = SpriteImage.new(@gfx, width: w, height: H, transparent_color: 0x01, use_transparent: true)
    @gfx.sync_file("/app/test/sprite_key.png", dest: "/cache/app/sprite_key/key.png")
    png.load_bmp("/cache/app/sprite_key/key.png")
    @imgs << png
    @gfx.draw_text(4, 82, "png 0x01", FmrbGfx::BLACK)
    @sprs << SpriteInstance.new(@gfx, png, x: 80, y: 80)
    @gfx.draw_text(80, 96, "00  01  49", FmrbGfx::BLACK)
    @gfx.present
  end
end
