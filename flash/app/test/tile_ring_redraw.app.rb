# See tile_ring_redraw.app.toml: TileMap.from_bytes, TileRing's clear_color,
# TileMap#set_tile with TileRing#invalidate, and a TileSheet keyed on 0xE3.
class TileRingRedrawApp < FmrbApp
  SRC   = "/app/test/tile_ring_redraw.png"
  DST   = "/cache/app/tile_ring_redraw/tiles.png"
  TS    = 16
  MAP_W = 10
  MAP_H = 6
  RING_W = 6                # ring canvas: 6x4 tiles (96x64)
  RING_H = 4
  VIEW_W = 5 * TS           # 5x3 tiles in view
  VIEW_H = 3 * TS
  GRASS = 0
  WATER = 1
  TREE  = 2
  SAND  = 3
  KEY   = 0xE3              # the tree's background (magenta)

  def on_create
    clear_user_area(FmrbGfx::WHITE)
    @gfx.sync_file(SRC, dest: DST)
    @checks = []
    bin = packed_map
    @map = TileMap.from_bytes(bin)
    check_map(@map, TileMap.from_bytes(json_map))

    # Two rings over the same map, one per canvas: A fills each square with
    # 0 first (the default), B does not (clear_color: nil).
    @ga = create_canvas_gfx(width: RING_W * TS, height: RING_H * TS)
    @gb = create_canvas_gfx(width: RING_W * TS, height: RING_H * TS)
    @sa = TileSheet.new(@ga, DST, cols: 4, source: SRC, transparent_color: KEY)
    @sb = TileSheet.new(@gb, DST, cols: 4, source: SRC, transparent_color: KEY)
    @ra = TileRing.new(@map, @sa, tiles_w: RING_W, tiles_h: RING_H)
    @rb = TileRing.new(@map, @sb, tiles_w: RING_W, tiles_h: RING_H, clear_color: nil)

    # 1. The map's left part (tiles 0..4). 2. Move right so tile column 10,
    # outside the map, lands in slot 4, which held column 4.
    both(0, 0)
    both(96, 0)
    # 3. Change a square in view and redraw only it, on ring A alone.
    @map.set_tile(7, 1, SAND)
    again = @ra.ensure_view(96, 0, VIEW_W, VIEW_H)
    @ra.invalidate(7, 1)
    redrawn = @ra.ensure_view(96, 0, VIEW_W, VIEW_H)
    @checks << ["same view: no draw", again == false]
    @checks << ["invalidate redraws", redrawn == true]

    @ga.present(160, 30)
    @gb.present(160, 120)
    draw_labels
    @gfx.present
  end

  def on_event(ev)
    return unless ev[:type] == :key_down
    c = ev[:character] || 0
    if c == 118 # v
      # Ask the ring canvas A for a 48x32 viewport: where it is honoured,
      # only that part of the ring is shown.
      @ga.set_viewport(16, 0, 48, 32)
      @ga.present(160, 30)
      Log.info("tile_ring_redraw: set_viewport(16, 0, 48, 32) on ring A")
    elsif c == 116 # t
      time_fill
    end
  end

  private

  def both(x, y)
    @ra.ensure_view(x, y, VIEW_W, VIEW_H)
    @rb.ensure_view(x, y, VIEW_W, VIEW_H)
  end

  # Time 50 full restamps of the 24-square ring, with and without the fill.
  def time_fill
    ring_c = TileRing.new(@map, @sa, tiles_w: RING_W, tiles_h: RING_H)
    ring_n = TileRing.new(@map, @sa, tiles_w: RING_W, tiles_h: RING_H, clear_color: nil)
    tc = restamp_ms(ring_c)
    tn = restamp_ms(ring_n)
    Log.info("tile_ring_redraw: 50 x 24 squares, fill #{tc} ms, no fill #{tn} ms")
    @gfx.fill_rect(4, 214, 300, 10, FmrbGfx::WHITE)
    @gfx.draw_text(4, 214, "50x24 sq: fill #{tc} ms, none #{tn} ms", FmrbGfx::BLACK)
    @gfx.present
    @ra.invalidate_all
    @ra.ensure_view(96, 0, VIEW_W, VIEW_H)
    @ga.present(160, 30)
  end

  def restamp_ms(ring)
    t0 = Machine.board_millis
    i = 0
    while i < 50
      ring.invalidate_all
      ring.ensure_view(0, 0, RING_W * TS, RING_H * TS)
      i += 1
    end
    Machine.board_millis - t0
  end

  def check_map(packed, json)
    same = true
    y = 0
    while y < MAP_H
      x = 0
      while x < MAP_W
        li = 0
        while li < 2
          same = false if packed.tile_at(x, y, layer: li) != json.tile_at(x, y, layer: li)
          li += 1
        end
        same = false if packed.walkable?(x, y) != json.walkable?(x, y)
        x += 1
      end
      y += 1
    end
    @checks << ["from_bytes bin = JSON", same]
    # walkable ids are 0 and 40: an id past 30 used to fall back to a scan
    json.set_tile(5, 5, 40)
    @checks << ["walkable? id 40", json.walkable?(5, 5) == true && json.walkable?(2, 1) == false]
    @checks << ["set_tile nil empties", (json.set_tile(1, 2, nil, layer: 1); json.tile_at(1, 2, layer: 1).nil?)]
  end

  # Ground: grass, water at (2,1) (3,1) and row 5 from x 6. Layer 1: trees.
  def ground(x, y)
    return WATER if y == 1 && (x == 2 || x == 3)
    return WATER if y == 5 && x >= 6
    GRASS
  end

  def tree?(x, y)
    (x == 1 && y == 2) || (x == 4 && y == 0) || (x == 8 && y == 2) || (x == 6 && y == 0)
  end

  def packed_map
    path = "tiles.png"
    walk = [0, 40]
    plane = MAP_W * MAP_H
    size = 20 + path.bytesize + walk.length + 2 * plane
    d = "\0" * size
    d.setbyte(0, 70) # "FMAP"
    d.setbyte(1, 77)
    d.setbyte(2, 65)
    d.setbyte(3, 80)
    d.setbyte(4, 1)
    d.setbyte(5, TS)
    d.setbyte(6, MAP_W)
    d.setbyte(8, MAP_H)
    d.setbyte(10, 2)
    d.setbyte(11, 4)
    d.setbyte(16, walk.length)
    d.setbyte(17, path.bytesize)
    off = 20
    i = 0
    while i < path.bytesize
      d.setbyte(off + i, path.getbyte(i))
      i += 1
    end
    off += path.bytesize
    k = 0
    while k < walk.length
      d.setbyte(off + k, walk[k])
      k += 1
    end
    off += walk.length
    y = 0
    while y < MAP_H
      x = 0
      while x < MAP_W
        d.setbyte(off + y * MAP_W + x, ground(x, y))
        d.setbyte(off + plane + y * MAP_W + x, tree?(x, y) ? TREE : 0xFF)
        x += 1
      end
      y += 1
    end
    d
  end

  def json_map
    l0 = []
    l1 = []
    y = 0
    while y < MAP_H
      r0 = []
      r1 = []
      x = 0
      while x < MAP_W
        r0 << ground(x, y).to_s
        r1 << (tree?(x, y) ? TREE.to_s : "null")
        x += 1
      end
      l0 << "[" + r0.join(",") + "]"
      l1 << "[" + r1.join(",") + "]"
      y += 1
    end
    "{\"format\":\"fmrb_map\",\"version\":1,\"tilesheet\":\"tiles.png\",\"tilesheet_cols\":4," \
      "\"tile_size\":16,\"width\":#{MAP_W},\"height\":#{MAP_H},\"walkable_tiles\":[0,40]," \
      "\"spawn\":{\"x\":0,\"y\":0},\"events\":[]," \
      "\"layers\":[{\"data\":[" + l0.join(",") + "]},{\"data\":[" + l1.join(",") + "]}]}"
  end

  def draw_labels
    g = @gfx
    y = 4
    @checks.each do |c|
      ok = c[1]
      g.draw_text(4, y, (ok ? "ok   " : "FAIL ") + c[0], ok ? FmrbGfx::BLACK : FmrbGfx::RED)
      Log.info("tile_ring_redraw: #{ok ? "ok" : "FAIL"} #{c[0]}")
      y += 12
    end
    g.draw_text(160, 18, "A: clear_color 0", FmrbGfx::BLACK)
    g.draw_text(160, 108, "B: clear_color nil", FmrbGfx::BLACK)
    g.draw_text(4, 100, "ring slots 0..5:", FmrbGfx::BLACK)
    g.draw_text(4, 112, "cols 6 7 8 9 10, none", FmrbGfx::BLACK)
    g.draw_text(4, 124, "slot 4 = col 10 (off", FmrbGfx::BLACK)
    g.draw_text(4, 136, "the map): A black,", FmrbGfx::BLACK)
    g.draw_text(4, 148, "B keeps column 4", FmrbGfx::BLACK)
    g.draw_text(4, 164, "A (7,1) sand; trees on", FmrbGfx::BLACK)
    g.draw_text(4, 176, "grass, no magenta", FmrbGfx::BLACK)
    g.draw_text(4, 192, "v: viewport  t: time", FmrbGfx::BLACK)
  end
end
