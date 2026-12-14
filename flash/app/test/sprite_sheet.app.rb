# See sprite_sheet.app.toml: people from one sheet by source rect, and the
# frame limit of this machine's family.
class SpriteSheetApp < FmrbApp
  CELL = 16
  KEY = 0x01
  # One body colour per direction (down, left, right, up).
  BODY = [0xE0, 0x1C, 0x03, 0xFC]

  def on_create
    clear_user_area(FmrbGfx::WHITE)
    @sheet = SpriteImage.new(@gfx, width: CELL * 2, height: CELL * 4,
                             transparent_color: KEY, use_transparent: true)
    @sheet.draw do |g|
      g.fill_rect(0, 0, CELL * 2, CELL * 4, KEY)
      dir = 0
      while dir < 4
        step = 0
        while step < 2
          x = step * CELL
          y = dir * CELL
          # Black outline (must stay black: only the key is see-through),
          # the body colour, and a foot that changes side with the step.
          g.fill_rect(x + 3, y + 1, 10, 12, FmrbGfx::BLACK)
          g.fill_rect(x + 4, y + 2, 8, 10, BODY[dir])
          g.fill_rect(x + (step == 0 ? 3 : 9), y + 13, 4, 3, FmrbGfx::BLACK)
          step += 1
        end
        dir += 1
      end
    end
    @gfx.draw_text(4, 4, "sheet", FmrbGfx::BLACK)
    @people = []
    dir = 0
    while dir < 4
      sp = SpriteInstance.new(@gfx, @sheet, x: 40 + dir * 24, y: 4)
      sp.source_rect = [0, dir * CELL, CELL, CELL]
      @people << sp
      dir += 1
    end
    # A rect that runs off the right edge: only its left half is the sheet.
    @cut = SpriteInstance.new(@gfx, @sheet, x: 200, y: 4)
    @cut.source_rect = [CELL + CELL / 2, 0, CELL, CELL]
    @gfx.draw_text(196, 24, "cut", FmrbGfx::BLACK)
    @gfx.draw_text(4, 34, "family: #{FmrbConst::HW_FAMILY}", FmrbGfx::BLACK)

    @frames = []
    i = 0
    while i < 16
      img = SpriteImage.new(@gfx, width: 12, height: 12)
      img.draw { |g| g.fill_rect(0, 0, 12, 12, (i * 37 + 0x25) & 0xFF) }
      @frames << img
      i += 1
    end
    @multi = []
    try_frames(9, 52)
    try_frames(16, 84)

    @step = 0
    @tick = 0
    @gfx.present
  end

  def on_update
    @tick += 1
    @step = 1 - @step
    dir = 0
    while dir < 4
      sp = @people[dir]
      sp.source_rect = [@step * CELL, dir * CELL, CELL, CELL]
      sp.move(40 + dir * 24 + (@tick % 8), 4)
      dir += 1
    end
    i = 0
    while i < @multi.length
      @multi[i][0].frame = @tick % @multi[i][1]
      i += 1
    end
    @gfx.present
    250
  end

  private

  def try_frames(n, y)
    begin
      sp = SpriteInstance.new(@gfx, @frames[0, n], x: 120, y: y)
      @multi << [sp, n]
      @gfx.draw_text(4, y + 2, "#{n} frames: ok", FmrbGfx::BLACK)
    rescue ArgumentError => e
      @gfx.draw_text(4, y + 2, "#{n} frames:", FmrbGfx::BLACK)
      @gfx.draw_text(4, y + 14, e.message, FmrbGfx::RED)
      Log.info("sprite_sheet: #{e.message}")
    end
  end
end
