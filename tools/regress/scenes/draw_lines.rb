# frozen_string_literal: true
#
# FmrbGfx#draw_lines (doc/line_batch_3d L1): many lines in one call, of one
# color and with a color a line, lines that run off the canvas, and the
# checks (the limit, the coords length, the color count) with their
# messages. The app is written here: it only gives the scene a canvas.

module DrawLinesSheet
  module_function

  def define
    Object.const_set(:DrawLinesSheetApp, Class.new(FmrbApp) do
      def on_create = clear_user_area
      def on_update = 100
    end)
  end

  # The error's message in the record, or the count drawn.
  def try(s)
    s.mark("drew #{yield}")
  rescue ArgumentError => e
    s.mark("ArgumentError: #{e.message}")
  end
end

Regress.app "draw_lines", nil do
  window w: 200, h: 120, name: "Lines"
  klass "DrawLinesSheetApp"
  inline { DrawLinesSheet.define }

  scene "one_color" do |s|
    s.start
    g = s.ivar(:@gfx)
    DrawLinesSheet.try(s) { g.draw_lines([0, 0, 199, 119, 0, 119, 199, 0, 10, 60, 190, 60], FmrbGfx::WHITE) }
    DrawLinesSheet.try(s) { g.draw_lines([], FmrbGfx::RED) }
    g.present
  end

  scene "per_line" do |s|
    s.start
    g = s.ivar(:@gfx)
    coords = []
    colors = []
    40.times do |i|
      coords.push(i * 5, 0, 199 - i * 5, 119)
      colors << (i * 37) % 256
    end
    DrawLinesSheet.try(s) { g.draw_lines(coords, colors) }
    g.present
  end

  scene "off_canvas" do |s|
    s.start
    g = s.ivar(:@gfx)
    DrawLinesSheet.try(s) do
      g.draw_lines([-20, 50, 100, 50, 150, -30, 150, 200, -40, -40, 260, 160, 300, 10, 400, 10], FmrbGfx::YELLOW)
    end
    g.present
  end

  # fill_triangles (L5): the same checks and forms
  scene "triangles" do |s|
    s.start
    g = s.ivar(:@gfx)
    DrawLinesSheet.try(s) { g.fill_triangles([0, 0, 60, 0, 0, 60, 60, 0, 60, 60, 0, 60], FmrbGfx::RED) }
    # a color each, more than one command holds
    coords = []
    25.times { |i| coords.push(i * 7, 70, i * 7 + 10, 70, i * 7, 100) }
    DrawLinesSheet.try(s) { g.fill_triangles(coords, Array.new(25) { |i| (i * 37) % 256 }) }
    # off the canvas, and nothing
    DrawLinesSheet.try(s) { g.fill_triangles([-30, -20, 50, 10, -10, 90, 300, 10, 400, 10, 300, 90], FmrbGfx::CYAN) }
    DrawLinesSheet.try(s) { g.fill_triangles([], FmrbGfx::RED) }
    DrawLinesSheet.try(s) { g.fill_triangles([0, 0, 10, 10], FmrbGfx::WHITE) }
    DrawLinesSheet.try(s) { g.fill_triangles([0, 0, 10, 10, 5, 5], [1, 2]) }
    DrawLinesSheet.try(s) { g.fill_triangles([0, 0, 1, 1, 2, 0] * (FmrbGfx.draw_lines_max + 1), FmrbGfx::WHITE) }
    g.present
  end

  scene "checks" do |s|
    s.start
    g = s.ivar(:@gfx)
    max = FmrbGfx.draw_lines_max
    s.mark("max #{max}")
    DrawLinesSheet.try(s) { g.draw_lines([0, 0, 10], FmrbGfx::WHITE) }
    DrawLinesSheet.try(s) { g.draw_lines([0, 0, 10, 10, 5, 5, 6, 6], [FmrbGfx::WHITE]) }
    DrawLinesSheet.try(s) { g.draw_lines([0, 0, 1, 1] * (max + 1), FmrbGfx::WHITE) }
    # The limit itself is drawn; its one long line is left out of the record
    n = g.draw_lines([0, 0, 1, 1] * max, FmrbGfx::WHITE)
    Regress::Rec.lines.pop
    s.mark("drew #{n} at the limit")
  end
end
