# See viewport_scroll.app.toml.
class ViewportScrollApp < FmrbApp
  TS = 16
  RING_W = 28
  RING_H = 16
  BUF_W = RING_W * TS
  BUF_H = RING_H * TS
  W = 426
  H = 240
  FRAME_MS = 34

  def on_create
    @gfx.clear(FmrbGfx::BLACK)
    @gfx.present
    @map = create_canvas_gfx(width: BUF_W, height: BUF_H)
    @slot = Array.new(RING_H, -1)  # world row in each slot, -1: white (the trap)
    @map.fill_rect(0, 0, BUF_W, BUF_H, FmrbGfx::WHITE)
    @vx = 0
    @vy = 100_000           # far down the world, so it can walk a long way
    @dir = -1
    @frames = 0
    stamp
    show
  end

  def on_event(ev)
    return unless ev[:type] == :key_down
    c = ev[:character] || 0
    @dir = 1 if c == 100    # d
    @dir = 0 if c == 115    # s
    @dir = -1 if c == 117   # u
  end

  def on_update
    return FRAME_MS if @dir == 0
    @vy += @dir * 2
    stamp
    show
    @frames += 1
    Log.info("viewport_scroll: #{@frames} frames, view_y #{@vy}") if @frames % 300 == 0
    FRAME_MS
  end

  private

  # TileRing's ensure_view: the rows coming into sight are filled black in
  # their slots on the hidden side, the slot no row in sight uses is filled
  # white, and the ring is presented. Any white on the screen is a row that
  # was not meant to be seen.
  def stamp
    r0 = @vy / TS
    r1 = (@vy + H - 1) / TS
    drew = false
    s = 0
    while s < RING_H
      want = -1
      r = r0
      while r <= r1
        want = r if r % RING_H == s
        r += 1
      end
      if @slot[s] != want
        @map.fill_rect(0, s * TS, BUF_W, TS, want < 0 ? FmrbGfx::WHITE : FmrbGfx::BLACK)
        @slot[s] = want
        drew = true
      end
      s += 1
    end
    @map.present(0, 0) if drew
  end

  def show
    @map.set_viewport(@vx % BUF_W, @vy % BUF_H, W, H)
    @gfx.present
  end
end
