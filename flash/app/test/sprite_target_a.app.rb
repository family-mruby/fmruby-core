# Regression check for the sprite image target (doc/area512_compat A4a,
# test/regress/screens/60_sprite_target.rb). This app draws into a sprite
# image all the time -- a green fill and eight dark green pixels a few ms apart, between
# set_target and reset_target -- and shows the image as a sprite inside a red
# frame on its own canvas. sprite_target_b draws yellow and cyan on its own
# canvas meanwhile. The display side keeps the image target per canvas, so
# nothing but green and dark green may ever show inside the red frame; when
# the target was one for the whole display, b's fills landed in this image.

class SpriteTargetAApp < FmrbApp
  SIZE = 48
  DARK = 0x10

  def on_create
    clear_user_area(FmrbGfx::BLACK)
    @img = SpriteImage.new(@gfx, width: SIZE, height: SIZE)
    @img.set_target
    @gfx.fill_rect(0, 0, SIZE, SIZE, FmrbGfx::GREEN)
    @img.reset_target
    @gfx.draw_rect(9, 9, SIZE + 2, SIZE + 2, FmrbGfx::RED)
    @spr = SpriteInstance.new(@gfx, @img, x: 10, y: 10)
    @gfx.present
    @n = 0
  end

  def on_update
    @n += 1
    @img.set_target
    @gfx.fill_rect(0, 0, SIZE, SIZE, FmrbGfx::GREEN)
    i = 0
    while i < 8
      @gfx.set_pixel((@n * 7 + i * 5) % SIZE, (i * 11) % SIZE, DARK)
      # A slow drawer: the target stays set while this task waits, as it
      # does while a Ruby loop works out what to draw next.
      Machine.delay_ms(3)
      i += 1
    end
    @img.reset_target
    @gfx.present
    Log.info("sprite_target_a: frame=#{@n}") if @n % 50 == 0
    50
  end
end
