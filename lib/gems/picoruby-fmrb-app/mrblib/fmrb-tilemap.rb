# TileSheet / TileMap — runtime support for fmrb_map JSON and its sister picture
# (a PNG, or an 8-bit BMP).
#
# Architecture (see plan):
#   - The tilesheet picture must already live on the graphics side (use
#     @gfx.sync_file to push it from core flash first).
#   - TileSheet wraps the loaded SpriteImage and exposes one stamp(index)
#     helper that issues a draw_tile RPC (sub-region copy onto the current
#     canvas, transparent_color honored). No SpriteInstance is allocated.
#   - TileMap parses fmrb_map JSON (web-editor format) and walks each layer
#     calling stamp once per cell, so the BG is baked into the canvas in a
#     single pass at app start.

# Wraps one SpriteImage, loaded from a picture, that holds a grid of tiles.
class TileSheet
  TILE = 16
  attr_reader :image, :cols, :rows, :tile_size

  # @param gfx       [FmrbGfx]
  # @param path      [String]  graphics-side picture path (already transferred)
  # @param cols      [Integer] tile columns in the sheet
  # @param rows      [Integer] tile rows. If nil, read from the picture's
  #                            header in `source`, or, without one, derived
  #                            from the size of `path` via @gfx.file_status
  #                            (an 8bpp BMP with the standard 1078-byte
  #                            header+palette; a PNG needs `source`).
  # @param tile_size [Integer] pixel size of one tile (default 16)
  # @param source    [String]  this side's copy of the picture (the one sent
  #                            with sync_file), read for its height
  def initialize(gfx, path, cols:, rows: nil, tile_size: TILE, source: nil)
    @gfx = gfx
    @tile_size = tile_size
    @cols = cols
    width = @cols * tile_size

    height = rows.nil? && source ? TileSheet.picture_height(source) : 0
    if height > 0
      @rows = height / tile_size
    elsif rows.nil?
      status = @gfx.file_status(path)
      unless status && status[:exists]
        raise "TileSheet: file not found on graphics side: #{path}"
      end
      # 8-bit indexed BMP layout: 14 + 40 + 256*4 = 1078 bytes of header+palette,
      # then width*height pixel bytes (width is a multiple of 16 in our use
      # case so no row padding to worry about).
      pixel_bytes = status[:size] - 1078
      @rows = pixel_bytes / (width * tile_size)
    else
      @rows = rows
    end
    height = @rows * tile_size

    @image = SpriteImage.new(gfx,
                             width: width, height: height,
                             transparent_color: 0, use_transparent: true)
    @image.load_bmp(path)
  end

  # The height of a PNG or BMP from its header, or 0 when it is neither.
  def self.picture_height(path)
    d = File.open(path, "r") { |f| f.read }
    return 0 if d.nil? || d.bytesize < 26
    if d.getbyte(0) == 0x89 && d.getbyte(1) == 80 && d.getbyte(2) == 78 && d.getbyte(3) == 71
      return ((d.getbyte(20) * 256 + d.getbyte(21)) * 256 + d.getbyte(22)) * 256 + d.getbyte(23)
    end
    return 0 unless d.getbyte(0) == 66 && d.getbyte(1) == 77
    h = ((d.getbyte(25) * 256 + d.getbyte(24)) * 256 + d.getbyte(23)) * 256 + d.getbyte(22)
    h = 4294967296 - h if h >= 2147483648 # top-down
    h
  rescue
    0
  end

  # Stamp tile #index onto the current canvas at (dst_x, dst_y). index is
  # row-major: row * cols + col. nil / negative indices are no-ops (used to
  # represent empty map cells).
  #
  # Optional clip_{x,y,w,h} restricts output to the given canvas rect: the
  # source/destination rects are intersected with it so a tile straddling the
  # rect edge is partially blitted instead of bleeding past it. Used by
  # TileMap#render_view for sub-tile scrolling.
  def stamp(index, dst_x:, dst_y:, clip_x: nil, clip_y: nil, clip_w: nil, clip_h: nil)
    return if index.nil? || index < 0
    sx = (index % @cols) * @tile_size
    sy = (index / @cols) * @tile_size
    w  = @tile_size
    h  = @tile_size
    if clip_x
      rx0 = dst_x > clip_x ? dst_x : clip_x
      ry0 = dst_y > clip_y ? dst_y : clip_y
      rx1_a = dst_x + w
      rx1_b = clip_x + clip_w
      rx1   = rx1_a < rx1_b ? rx1_a : rx1_b
      ry1_a = dst_y + h
      ry1_b = clip_y + clip_h
      ry1   = ry1_a < ry1_b ? ry1_a : ry1_b
      return if rx0 >= rx1 || ry0 >= ry1
      sx += rx0 - dst_x
      sy += ry0 - dst_y
      w   = rx1 - rx0
      h   = ry1 - ry0
      dst_x = rx0
      dst_y = ry0
    end
    @gfx.draw_tile_raw(@image.id, sx, sy, w, h, dst_x, dst_y)
  end

  def destroy
    @image.destroy if @image
    @image = nil
  end
end

# Wraps a map document: the packed .map.bin form (preferred) or the fmrb_map
# JSON it is generated from.
#
# Prefer the packed form on the device. A 64x64 map is 4096 tile ids; as JSON
# those become 4096 Integer objects inside 64 Arrays, and on the device that
# costs seconds before the parser's own overhead is counted -- the RPG demo
# spent 39 s in TileMap.new. Packed, the tiles stay in the String that was
# read from the file and a tile is one getbyte, so loading is the read itself.
#
# Layout (little-endian; tools/map_json2bin.rb writes it):
#
#   0  4  magic "FMAP"
#   4  1  version (1)
#   5  1  tile_size
#   6  2  width
#   8  2  height
#   10 1  layer_count
#   11 1  tilesheet_cols
#   12 2  spawn_x
#   14 2  spawn_y
#   16 1  walkable_count
#   17 1  tilesheet path length
#   18 1  event_count
#   19 1  reserved (0)
#   20 .. tilesheet path
#      .. walkable tile ids (one byte each)
#      .. layers, bottom first: layer_count * width * height bytes, row major
#      .. events: x u16, y u16, id u16, name length u8, name
#
# An empty cell is 0xFF, which tile_at reports as nil the way a JSON null does.
class TileMap
  FORMAT  = "fmrb_map"
  VERSION = 1
  EMPTY   = 0xFF

  attr_reader :width, :height, :tile_size, :tilesheet_path,
              :tilesheet_cols, :layers, :events, :walkable_tiles, :spawn_x, :spawn_y,
              :layer_count

  # @param path [String] core-side path readable by File.open, either the
  #                      packed .map.bin or the .map.json it came from
  def initialize(path)
    data = File.open(path, "r") { |f| f.read }
    if packed?(data)
      load_packed(data)
    else
      load_json(data)
    end
  end

  # Return the tile id at (x, y) on the given layer, or nil if out of range
  # or empty.
  def tile_at(x, y, layer: 0)
    return nil if x < 0 || y < 0 || x >= @width || y >= @height
    if @packed
      off = @layer_offsets[layer]
      return nil unless off
      v = @packed.getbyte(off + y * @width + x)
      return nil if v.nil? || v == EMPTY
      v
    else
      lyr = @layers[layer]
      return nil unless lyr
      data = lyr["data"]
      return nil unless data.is_a?(Array)
      row = data[y]
      return nil unless row.is_a?(Array)
      row[x]
    end
  end

  # True if the tile at (x, y) is in walkable_tiles. Out-of-range = false.
  def walkable?(x, y)
    t = tile_at(x, y)
    return false if t.nil?
    # A bit per tile id rather than walkable_tiles.include?: include? is
    # Enumerable's Ruby version here (a block call per element, ~0.4 ms each),
    # and this is asked on every attempted step.
    if @walkable_mask
      ((@walkable_mask >> t) & 1) == 1
    else
      @walkable_tiles.index(t) ? true : false
    end
  end

  # Render all layers onto the current canvas via repeated draw_tile stamps.
  # (origin_x, origin_y) = where the top-left tile maps to on the canvas.
  # max_cols / max_rows clip the rendered region (used for fixed-size viewports
  # that are smaller than the underlying map).
  def render(sheet, origin_x:, origin_y:, max_cols: nil, max_rows: nil)
    cols = max_cols ? (@width  < max_cols ? @width  : max_cols) : @width
    rows = max_rows ? (@height < max_rows ? @height : max_rows) : @height

    li = 0
    while li < @layer_count
      y = 0
      while y < rows
        x = 0
        while x < cols
          sheet.stamp(tile_at(x, y, layer: li),
                      dst_x: origin_x + x * @tile_size,
                      dst_y: origin_y + y * @tile_size)
          x += 1
        end
        y += 1
      end
      li += 1
    end
  end

  # Render only the tiles that intersect the viewport rect, with sub-tile
  # offset support. (origin_x, origin_y) is where the viewport's top-left
  # corner lands on the canvas; (view_x, view_y) is the top-left of the
  # viewport expressed in full-map pixel coordinates.
  def render_view(sheet, origin_x:, origin_y:, view_x:, view_y:, view_w:, view_h:)
    ts = @tile_size
    col0 = view_x / ts
    col0 = 0 if col0 < 0
    col1 = (view_x + view_w - 1) / ts
    col1 = @width - 1 if col1 > @width - 1
    row0 = view_y / ts
    row0 = 0 if row0 < 0
    row1 = (view_y + view_h - 1) / ts
    row1 = @height - 1 if row1 > @height - 1
    return if col0 > col1 || row0 > row1

    li = 0
    while li < @layer_count
      y = row0
      while y <= row1
        x = col0
        while x <= col1
          sheet.stamp(tile_at(x, y, layer: li),
                      dst_x: origin_x + x * ts - view_x,
                      dst_y: origin_y + y * ts - view_y,
                      clip_x: origin_x, clip_y: origin_y,
                      clip_w: view_w,   clip_h: view_h)
          x += 1
        end
        y += 1
      end
      li += 1
    end
  end

  # Find an event placed at tile (x, y), or nil. Linear scan; map events are
  # typically a handful per map.
  def event_at(x, y)
    i = 0
    while i < @events.size
      ev = @events[i]
      return ev if ev["x"] == x && ev["y"] == y
      i += 1
    end
    nil
  end

  private def packed?(data)
    data.bytesize >= 20 &&
      data.getbyte(0) == 70 && data.getbyte(1) == 77 &&   # "FM"
      data.getbyte(2) == 65 && data.getbyte(3) == 80      # "AP"
  end

  private def u16(data, off)
    data.getbyte(off) | (data.getbyte(off + 1) << 8)
  end

  # Pull `len` bytes out as a String. Built byte by byte on purpose: String#[]
  # counts characters, and this buffer is binary, so a byte >= 0x80 anywhere
  # earlier would shift every character index after it.
  private def sub_bytes(data, off, len)
    s = " " * len
    i = 0
    while i < len
      s.setbyte(i, data.getbyte(off + i))
      i += 1
    end
    s
  end

  private def load_packed(data)
    version = data.getbyte(4)
    raise "TileMap: unsupported packed version: #{version}" if version != VERSION

    @packed         = data
    @tile_size      = data.getbyte(5)
    @tile_size      = 16 if @tile_size <= 0
    @width          = u16(data, 6)
    @height         = u16(data, 8)
    @layer_count    = data.getbyte(10)
    @tilesheet_cols = data.getbyte(11)
    @spawn_x        = u16(data, 12)
    @spawn_y        = u16(data, 14)
    walkable_count  = data.getbyte(16)
    path_len        = data.getbyte(17)
    event_count     = data.getbyte(18)

    off = 20
    @tilesheet_path = sub_bytes(data, off, path_len)
    off += path_len

    @walkable_tiles = []
    i = 0
    while i < walkable_count
      @walkable_tiles << data.getbyte(off + i)
      i += 1
    end
    off += walkable_count
    build_walkable_mask

    # The tiles are left in the String: a layer is just an offset into it.
    plane = @width * @height
    @layer_offsets = []
    i = 0
    while i < @layer_count
      @layer_offsets << off + i * plane
      i += 1
    end
    off += @layer_count * plane

    # Events are few, so they become the same Hashes the JSON form produces
    # and every caller already expects.
    @events = []
    i = 0
    while i < event_count
      ex = u16(data, off)
      ey = u16(data, off + 2)
      id = u16(data, off + 4)
      name_len = data.getbyte(off + 6)
      name = sub_bytes(data, off + 7, name_len)
      @events << { "x" => ex, "y" => ey, "id" => id, "data" => { "name" => name } }
      off += 7 + name_len
      i += 1
    end

    @layers = nil
  end

  private def load_json(text)
    # NOTE: bare `JSON` is looked up as TileMap::JSON first under picoruby's
    # constant resolution (same trap as feedback_picoruby_mixin_const_lookup).
    obj = ::JSON.parse(text)
    raise "TileMap: unexpected format: #{obj["format"]}" if obj["format"] != FORMAT
    raise "TileMap: unsupported version: #{obj["version"]}" if obj["version"] != VERSION

    @packed         = nil
    @width          = obj["width"].to_i
    @height         = obj["height"].to_i
    @tile_size      = obj["tile_size"].to_i
    @tile_size      = 16 if @tile_size <= 0
    @tilesheet_path = obj["tilesheet"]
    @tilesheet_cols = obj["tilesheet_cols"].to_i
    @layers         = obj["layers"] || []
    @layer_count    = @layers.size
    @events         = obj["events"] || []
    @walkable_tiles = obj["walkable_tiles"] || []
    build_walkable_mask
    sp = obj["spawn"] || {}
    @spawn_x = (sp["x"] || 0).to_i
    @spawn_y = (sp["y"] || 0).to_i
  end

  # One bit per walkable tile id, so walkable? is a shift and a mask. Ids that
  # do not fit leave the mask unset and walkable? falls back to a scan.
  private def build_walkable_mask
    mask = 0
    i = 0
    while i < @walkable_tiles.size
      t = @walkable_tiles[i]
      unless t.is_a?(Integer) && t >= 0 && t < 30
        @walkable_mask = nil
        return
      end
      mask |= (1 << t)
      i += 1
    end
    @walkable_mask = mask
  end
end

# Ring-buffer tile renderer for the hardware-scrolled canvas viewport
# (FmrbGfx#set_viewport, Modern/P4 only).
#
# The backing canvas is a small torus (viewport + 1 tile of margin, e.g.
# 12x12 tiles for a 176x176 viewport). Each world tile column/row maps to
# buffer slot (tile % buf_tiles); as the camera moves, only the tiles that
# newly enter the visible range are stamped into their slot on the hidden
# side of the torus. Per frame this is usually zero stamps, at most one
# column/row worth when the camera crosses a tile boundary.
#
# Usage:
#   ring = TileRing.new(map, sheet, tiles_w: 12, tiles_h: 12)
#   # per frame:
#   stamped = ring.ensure_view(view_x, view_y, view_w, view_h)
#   map_gfx.present(origin_x, origin_y) if stamped   # commit what was stamped
#   map_gfx.set_viewport(view_x % ring.buf_w, view_y % ring.buf_h, view_w, view_h)
class TileRing
  attr_reader :buf_w, :buf_h

  # @param map     [TileMap]   world data
  # @param sheet   [TileSheet] tilesheet bound to the ring canvas gfx
  # @param tiles_w [Integer]   buffer width in tiles (>= visible tiles + 1)
  # @param tiles_h [Integer]   buffer height in tiles
  def initialize(map, sheet, tiles_w:, tiles_h:)
    @map = map
    @sheet = sheet
    @tw = tiles_w
    @th = tiles_h
    @ts = map.tile_size
    @buf_w = @tw * @ts
    @buf_h = @th * @ts
    # stamped[slot_y][slot_x] = world tile key currently in that slot (-1 = empty)
    @stamped = Array.new(@th) { Array.new(@tw, -1) }
  end

  # Stamp any missing tiles for the world-pixel rect (view_x, view_y, w, h).
  # Cheap when nothing changed: skips entirely while the visible tile range
  # stays the same as the previous call.
  #
  # Returns true when it drew something. The caller MUST present the ring
  # canvas in that case: the canvas is committed on present (the compositor
  # reads the committed buffer, never the one being drawn into), so tiles
  # stamped without a following present never reach the screen -- the
  # viewport then scrolls over whatever the last present left there, which
  # looks like the same patch of world repeating forever.
  def ensure_view(view_x, view_y, view_w, view_h)
    ts = @ts
    tx0 = view_x / ts
    ty0 = view_y / ts
    tx1 = (view_x + view_w - 1) / ts
    ty1 = (view_y + view_h - 1) / ts
    return false if tx0 == @last_tx0 && ty0 == @last_ty0 &&
                    tx1 == @last_tx1 && ty1 == @last_ty1
    @last_tx0 = tx0
    @last_ty0 = ty0
    @last_tx1 = tx1
    @last_ty1 = ty1

    map_w = @map.width
    layer_count = @map.layer_count
    drew = false
    ty = ty0
    while ty <= ty1
      row = @stamped[ty % @th]
      dst_y = (ty % @th) * ts
      tx = tx0
      while tx <= tx1
        key = ty * map_w + tx
        sx = tx % @tw
        if row[sx] != key
          # Stamp every layer in order. NOTE: a slot is not cleared first,
          # so maps whose bottom layer has empty (nil) cells would leave
          # stale pixels; fmrb_map ground layers are fully populated.
          li = 0
          while li < layer_count
            @sheet.stamp(@map.tile_at(tx, ty, layer: li),
                         dst_x: sx * ts, dst_y: dst_y)
            li += 1
          end
          row[sx] = key
          drew = true
        end
        tx += 1
      end
      ty += 1
    end
    drew
  end
end
