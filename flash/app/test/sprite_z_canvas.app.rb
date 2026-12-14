# Check of the sprite z after placing and the extra canvas limit
# (doc/game_tiles_sprites S3 and C1). Top: three pairs of a red and a blue
# square, overlapping. Left: as placed (red z 1, blue z 2): blue in front.
# Middle: red.z = 3 after placing: red in front. Right: red.z = 3, then
# blue.z = 5: blue in front again. Key z swaps the left pair's z each time.
# Below: four extra canvases asked for, each shown as a small coloured box
# with "ok", or the RuntimeError's message in red. Modern: all four ok.
# Retro: two ok, the third "Extra canvas limit reached (2, Retro)".
# See sprite_z_canvas.app.toml: SpriteInstance#z= and create_canvas_gfx's
# per-family limit.
class SpriteZCanvasApp < FmrbApp
  SIZE = 24

  def on_create
    clear_user_area(FmrbGfx::WHITE)
    @red = square(0xE0)
    @blue = square(0x03)
    @gfx.draw_text(4, 4, "family: #{FmrbConst::HW_FAMILY}", FmrbGfx::BLACK)

    # Left: as placed.
    @left = pair(20, "blue front")
    # Middle: red brought forward after placing.
    mid = pair(120, "red front")
    mid[0].z = 3
    # Right: red forward, then blue past it.
    right = pair(220, "blue front")
    right[0].z = 3
    right[1].z = 5
    @gfx.draw_text(4, 70, "z read back: #{mid[0].z},#{right[1].z} (3,5)", FmrbGfx::BLACK)

    @canvases = []
    i = 0
    while i < 4
      try_canvas(i)
      i += 1
    end
    @gfx.present
    show_canvases
  end

  def on_event(ev)
    return unless ev[:type] == :key_down
    if (ev[:character] || 0) == 122 # z
      a = @left[0]
      b = @left[1]
      za = a.z
      a.z = b.z
      b.z = za
      Log.info("sprite_z_canvas: left red z=#{a.z} blue z=#{b.z}")
      @gfx.present
      show_canvases
    end
  end

  private

  def square(color)
    img = SpriteImage.new(@gfx, width: SIZE, height: SIZE)
    img.draw do |g|
      g.fill_rect(0, 0, SIZE, SIZE, FmrbGfx::BLACK)
      g.fill_rect(2, 2, SIZE - 4, SIZE - 4, color)
    end
    img
  end

  def pair(x, expect)
    r = SpriteInstance.new(@gfx, @red, x: x, y: 24, z: 1)
    b = SpriteInstance.new(@gfx, @blue, x: x + 12, y: 30, z: 2)
    @gfx.draw_text(x, 58, expect, FmrbGfx::BLACK)
    [r, b]
  end

  def try_canvas(i)
    y = 90 + i * 24
    begin
      g = create_canvas_gfx(width: 40, height: 18)
      g.clear([0x1C, 0xFC, 0x1F, 0xE3][i])
      g.draw_text(2, 4, "c#{i + 1}", FmrbGfx::BLACK)
      @canvases << [g, 120, y]
      @gfx.draw_text(4, y + 4, "canvas #{i + 1}: ok", FmrbGfx::BLACK)
    rescue RuntimeError => e
      @gfx.draw_text(4, y + 4, "canvas #{i + 1}: #{e.message}", FmrbGfx::RED)
      Log.info("sprite_z_canvas: #{e.message}")
    end
  end

  def show_canvases
    i = 0
    while i < @canvases.length
      c = @canvases[i]
      c[0].present(c[1], c[2])
      i += 1
    end
  end
end
