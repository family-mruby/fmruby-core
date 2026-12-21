# FmrbGfx's methods written in Ruby alone, over the simple forms (*_raw) and
# the font table (FONT_METRICS) each base defines: one file for both bases.
# The mruby gem loads it with the rest of mrblib; the Spinel apps take it in
# through tools/spinel/gen_app_combined.rb, after the Spinel base
# (main/ruby/spinel/fmrb_app_base_spinel.rb), as they take fmrb-picture.rb.
#
# Written so Spinel compiles it as well as mruby runs it: while loops rather
# than blocks, no constant Array or Hash made here, arguments whose types the
# callers fix. The rest of FmrbGfx (the C half for mruby, the FFI wrappers for
# Spinel) stays in each base.
class FmrbGfx
  # Corner radius of a drawn control: a button (draw_button) and every box
  # FmrbUI draws (Button, Toggle, the Stepper's outer corners, the top
  # corners of a tab). The one place this radius is set. Not the window's
  # corner, FmrbApp::CORNER_R, which is the shape of the window.
  CORNER_R = 2

  # The canvas this object draws on has another size now (the window was
  # resized, or a restored app's window is on another screen, doc/checkpoint
  # F4): what :center and canvas_width / canvas_height answer.
  def _canvas_size(width, height)
    @canvas_width = width
    @canvas_height = height
    nil
  end

  # Set the text scale multiplier (1..4). Applies on top of the active font.
  def set_text_size(size)
    @current_text_size = size
    set_text_size_raw(size)
    self
  end

  # Draw a single line of text at (x, y).
  # @param mixed [Boolean] When true, ASCII bytes render with the system
  #   Font0 (6x8) and UTF-8 multi-byte runs render with misaki_8 (8x8).
  #   The current_font selection is preserved on either side of the call.
  def draw_text(x, y, str, color, bg_color = nil, mixed: false)
    draw_text_raw(x, y, str, color, bg_color || -1, mixed)
  end

  # Positional-argument form of draw_text(..., mixed: true).
  #
  # Keyword arguments build a Hash on every call in mruby, which is not
  # acceptable on a redraw path that must not allocate (FmrbUI#flush). This
  # form renders ASCII with Font0 (6x8) and multi-byte UTF-8 runs with
  # misaki_8 (8x8) without touching the current font selection.
  def draw_text_mixed(x, y, str, color, bg_color = nil)
    draw_text_raw(x, y, str, color, bg_color || -1, true)
  end

  # Compute the rendered pixel width of a string with the given font.
  # When family/size are omitted, the currently selected font is used.
  # Multi-byte UTF-8 glyphs are counted as full-width (char_w * 2) for
  # the :default font, because Font0 has no CJK glyphs and apps that
  # mix ASCII and CJK typically render the CJK portion with misaki_8
  # at twice the cell width.
  def text_width(str, family = nil, size = nil)
    key = font_key(family, size)
    metrics = FONT_METRICS[key] || FONT_METRICS[[:default]]
    char_w = metrics[:char_w]
    half_w = metrics[:half_w] || char_w
    kana_w = metrics[:kana_w] || char_w
    # Font0 has no CJK glyphs, so the default font renders a multi-byte run
    # hybrid with misaki_8; count that at 8px to match what is drawn.
    wide_w = (key == [:default]) ? 8 : char_w
    bytes = str.bytes
    width = 0
    i = 0
    n = bytes.length
    while i < n
      b = bytes[i]
      if b < 0x80
        width += half_w
        i += 1
      elsif b < 0xC0
        # Stray continuation byte: skip
        i += 1
      else
        seq_len = if b < 0xE0 then 2
                  elsif b < 0xF0 then 3
                  else 4
                  end
        # Half-width katakana (U+FF61-U+FF9F) is EF BD A1..EF BE 9F and draws
        # in a half cell like ASCII, not a full one.
        b1 = (i + 1 < n) ? bytes[i + 1] : 0
        b2 = (i + 2 < n) ? bytes[i + 2] : 0
        halfkana = (seq_len == 3 && b == 0xEF &&
                    ((b1 == 0xBD && b2 >= 0xA1) || (b1 == 0xBE && b2 <= 0x9F)))
        width += halfkana ? kana_w : wide_w
        i += seq_len
      end
    end
    width * @current_text_size
  end

  # Glyph cell height in pixels for the given font (current font by default),
  # multiplied by the current text size.
  def font_height(family = nil, size = nil)
    key = font_key(family, size)
    metrics = FONT_METRICS[key] || FONT_METRICS[[:default]]
    metrics[:line_h] * @current_text_size
  end

  # A rounded button: filled with fill, label centred in fg with the current
  # font. Only the picture -- the click target is the app's
  # (FmrbUI::HitAreas#add), so a screen redrawn every time draws a button
  # and adds its target in two lines. The corners are CORNER_R, as FmrbUI's.
  def draw_button(x, y, w, h, label, fill, fg, radius = CORNER_R)
    fill_round_rect(x, y, w, h, radius, fill)
    draw_text(x + (w - text_width(label)) / 2, y + (h - font_height) / 2, label, fg)
    self
  end

  # Blit a SpriteImage onto this canvas using a 1bpp mask cutout. Pixels
  # are sampled from the SpriteImage at local (xx, yy) and written at
  # (x+xx, y+yy) only where the mask bit is set.
  # @param image_id [Integer] SpriteImage id (from SpriteImage#id)
  # @param mask_id  [Integer] mask id (from create_mask)
  # @param x [Integer]
  # @param y [Integer]
  def draw_image_masked(image_id, mask_id, x:, y:)
    draw_image_masked_raw(image_id, mask_id, x, y)
  end

  # Stamp the sub-region (src_x, src_y, w, h) of a SpriteImage onto this
  # canvas at (dst_x, dst_y). Source pixels equal to the SpriteImage's
  # transparent_color (when use_transparent is set) are skipped. No
  # SpriteInstance is allocated; the stamp is a one-shot canvas write.
  # Designed for stateless BG tile rendering.
  # @param image_id [Integer] SpriteImage id (typically a tilesheet)
  # @param src_x [Integer] source rect top-left x inside the SpriteImage
  # @param src_y [Integer] source rect top-left y
  # @param w [Integer] source rect width (= dest width)
  # @param h [Integer] source rect height
  # @param dst_x [Integer] destination x on this canvas
  # @param dst_y [Integer] destination y on this canvas
  # @param scale [Integer] 2..32 draws each pixel scale x scale, -2..-32
  #   draws 1/|scale| of the size (draw_tile_scaled_raw); 1 is as is
  def draw_tile(image_id, src_x, src_y, w, h, dst_x:, dst_y:, scale: 1)
    if scale == 1
      draw_tile_raw(image_id, src_x, src_y, w, h, dst_x, dst_y)
    else
      draw_tile_scaled_raw(image_id, src_x, src_y, w, h, dst_x, dst_y, scale, 0, 0, 0, 0)
    end
  end

  # Draw a thick line by stacking parallel 1-pixel lines along the
  # perpendicular direction. The graphics backend has no native thick-line
  # primitive, so this is implemented in Ruby. Aliased on top of draw_line.
  def draw_thick_line(x0, y0, x1, y1, thickness, color)
    t = thickness.to_i
    if t <= 1
      draw_line(x0, y0, x1, y1, color)
      return self
    end
    dx = x1 - x0
    dy = y1 - y0
    len_sq = dx * dx + dy * dy
    if len_sq == 0
      # Degenerate: draw a small filled square centered on (x0,y0)
      fill_rect(x0 - t / 2, y0 - t / 2, t, t, color)
      return self
    end
    len = Math.sqrt(len_sq)
    nx = -dy.to_f / len
    ny = dx.to_f / len
    half = (t - 1) / 2
    k = -half
    while k <= (t - 1 - half)
      ox = (nx * k).round
      oy = (ny * k).round
      draw_line(x0 + ox, y0 + oy, x1 + ox, y1 + oy, color)
      k += 1
    end
    self
  end

  # Make sure a file on graphics-audio matches the local one, transferring it
  # only when it differs (size + CRC32). Use this for assets: checking
  # file_status[:exists] instead leaves an edited asset stale forever.
  # dest: destination path on graphics-audio (defaults to same as source path)
  def sync_file(path, dest: nil)
    sync_file_raw(path, dest || path)
  end

  # Transfer a file from core to graphics-audio LittleFS unconditionally.
  # Prefer sync_file unless you know the destination has to be rewritten.
  # dest: destination path on graphics-audio (defaults to same as source path)
  def transfer_file(path, dest: nil)
    transfer_file_raw(path, dest || path)
  end

  # Draw a previously created image on the canvas
  # scale_x/scale_y: scaling factor (1.0 = original size, 2.0 = double, 0.5 = half)
  # When scale_y is 0.0, it uses the same value as scale_x (uniform scaling)
  def draw_image(image_id, x: 0, y: 0, scale_x: 1.0, scale_y: 0.0)
    draw_image_raw(image_id, x, y, scale_x, scale_y)
  end

  # High-level API: transfer if needed, create, draw, delete
  # coord: [x, y] array, :center symbol, or nil (defaults to [0,0])
  # mode: :fade_in (reserved for future use)
  def load_image(path, coord: nil, mode: nil)
    sync_file(path)

    # Create image from local file
    img = create_image(path)
    return if img.nil?

    img_id = img[:id]
    img_w = img[:width]
    img_h = img[:height]

    # Calculate position
    if coord == :center
      x = (area_width - img_w) / 2
      y = (area_height - img_h) / 2
    elsif coord
      x = coord[0]
      y = coord[1]
    else
      x = 0
      y = 0
    end

    draw_image(img_id, x: x, y: y)
    present
    delete_image(img_id)
  end

  # Normalize a (family, size) pair against the current selection so the
  # metrics lookup matches the FONT_METRICS key used at set_font time.
  private def font_key(family, size)
    return @current_font if family.nil?
    family == :default ? [:default] : [family, (size || 8)]
  end
end
