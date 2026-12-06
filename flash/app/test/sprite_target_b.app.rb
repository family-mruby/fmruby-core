# The other half of the sprite image target check (sprite_target_a.app.rb):
# fills its own canvas with yellow and cyan in turn, every 50 ms, while
# sprite_target_a draws into its sprite image. These colours must stay on
# this app's canvas.

class SpriteTargetBApp < FmrbApp
  def on_create
    @n = 0
  end

  def on_update
    @n += 1
    color = (@n % 2 == 1) ? FmrbGfx::YELLOW : FmrbGfx::CYAN
    @gfx.fill_rect(0, 0, @user_area_width, @user_area_height, color)
    @gfx.present
    Log.info("sprite_target_b: frame=#{@n}") if @n % 50 == 0
    50
  end
end
