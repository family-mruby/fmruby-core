# See tile_probe.app.toml.
class TileProbeApp < FmrbApp
  IW = 200
  IH = 140
  KEY = 0xE3

  def on_create
    @a = SpriteImage.new(@gfx, width: IW, height: IH)
    @a.draw { |g| pattern(g, 0x49) }
    @b = SpriteImage.new(@gfx, width: IW, height: IH, transparent_color: KEY, use_transparent: true)
    @b.draw { |g| pattern(g, KEY) }
    @step = 0
  end

  def pattern(g, ground)
    g.fill_rect(0, 0, IW, IH, ground)
    i = 0
    while i < 40
      g.fill_rect((i * 53) % IW, (i * 37) % IH, 5 + i % 17, 3 + i % 11, (i * 29 + 3) & 0xFF)
      g.draw_line((i * 31) % IW, 0, (i * 71) % IW, IH - 1, (i * 13) & 0xFF)
      i += 1
    end
  end

  # The answer to get_pixel comes behind everything still queued.
  def measure(name, count, image, w, h)
    @gfx.get_pixel(20, 20)
    t = Machine.board_millis
    i = 0
    while i < count
      @gfx.draw_tile_raw(image.id, (i * 16) % (IW - w + 1), 0, w, h, 20 + i % 4, 20)
      i += 1
    end
    @gfx.get_pixel(20, 20)
    Log.info "tile_probe: #{name}: #{count} of #{w}x#{h} in #{Machine.board_millis - t} ms"
  end

  def picture
    g = @gfx
    g.fill_rect(1, 11, 238, 168, 0x92)
    a = @a.id
    b = @b.id
    g.draw_tile_raw(a, 0, 0, 100, 60, 10, 20)
    g.draw_tile_raw(b, 0, 0, 100, 60, 60, 50)
    g.draw_tile_raw(a, 20, 20, 60, 40, -30, 100)      # left edge
    g.draw_tile_raw(b, 20, 20, 60, 40, 210, 60)       # right edge
    g.draw_tile_raw(b, 30, 10, 60, 40, 140, -20)      # top edge
    g.draw_tile_raw(a, 30, 10, 60, 40, 90, 160)       # bottom edge
    g.draw_tile_raw(a, IW - 20, IH - 10, 50, 40, 170, 30)   # past the image
    g.draw_tile_raw(b, IW - 40, 0, 200, 200, 160, 110)
    @a.draw { |t| t.draw_tile_raw(a, 0, 0, 80, 60, 7, 5) }  # onto itself
    g.draw_tile_raw(a, 0, 0, 90, 70, 40, 105)
    g.present
  end

  def on_update
    case @step
    when 0 then measure("large", 10, @a, 198, 140)
    when 1 then measure("large, see-through", 10, @b, 198, 140)
    when 2 then measure("small", 300, @a, 16, 16)
    when 3 then measure("small, see-through", 300, @b, 16, 16)
    when 4
      picture
      Log.info "tile_probe: end"
    end
    @step += 1
    300
  end
end

TileProbeApp.new.start
