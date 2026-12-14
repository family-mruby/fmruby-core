# Check of showing and hiding extra canvases (doc/game_tiles_sprites C2).
# Two extra canvases: A (green, left) and B (yellow, right), drawn once.
# Key h hides or shows B; shown again it must have its picture. With B
# hidden, Ctrl+Tab away and back: B stays hidden, A comes back. Key d
# destroys A (its slot freed) and makes C (cyan) in its place; key p
# presents every canvas (B's presents are not sent while it is hidden).
# The status line says what visible? reads and the canvas ids.
class CanvasVisibleApp < FmrbApp
  def on_create
    @a = make(0x1C, "A")
    @b = make(0xFC, "B")
    @c = nil
    status
    present_all
  end

  def on_event(ev)
    return unless ev[:type] == :key_down
    ch = ev[:character] || 0
    if ch == 104 # h
      @b.set_visible(!@b.visible?)
      Log.info("canvas_visible: B visible?=#{@b.visible?}")
    elsif ch == 100 && @a # d
      @a.destroy
      @a = nil
      @c = make(0x1F, "C")
      Log.info("canvas_visible: A destroyed, C on canvas #{@c.canvas_id}")
    elsif ch == 112 # p
      present_all
    end
    status
    present_all
  end

  private

  def make(color, name)
    g = create_canvas_gfx(width: 80, height: 60)
    g.clear(color)
    g.fill_rect(10, 10, 60, 40, FmrbGfx::BLACK)
    g.draw_text(30, 26, name, FmrbGfx::WHITE)
    g
  end

  def status
    @gfx.clear(FmrbGfx::WHITE)
    @gfx.draw_text(4, 4, "h: hide/show B  d: destroy A, make C", FmrbGfx::BLACK)
    @gfx.draw_text(4, 16, "B visible?=#{@b.visible?}", FmrbGfx::BLACK)
    @gfx.draw_text(4, 28, "A=#{@a ? @a.canvas_id : '-'} B=#{@b.canvas_id} C=#{@c ? @c.canvas_id : '-'}",
                   FmrbGfx::BLACK)
    @gfx.present
  end

  def present_all
    @a.present(20, 80) if @a
    @b.present(140, 80)
    @c.present(20, 160) if @c
  end
end
