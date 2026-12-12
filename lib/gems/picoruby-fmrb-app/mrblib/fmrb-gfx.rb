# FmrbGfx - Graphics API for Family mruby applications
# Core class is defined in C (gfx.c). The methods on the app boundary
# (sig/fmrb_gfx.rbs, doc/app_boundary) are generated C methods; the ones
# here are the Ruby wrappers: optional and keyword arguments over the
# simple forms named *_raw, and what the object itself still keeps (the
# font and the canvas size). The canvas, the drawing origin and the area are
# the C side's (its drawer): canvas_id, origin_x ... read them from there.
#
# FmrbGfx draws, and that includes the text helpers mixed in from FmrbText
# (fit_text, wrap_text, draw_text_lines) and the rounded button picture
# (draw_button). What can be clicked is FmrbUI's: its widgets, or
# FmrbUI::HitAreas for a screen redrawn every time
# (doc/reference/screen_helpers.md).

class FmrbGfx
  # Color constants (8-bit RGB332 format: 3-bit R, 3-bit G, 2-bit B)
  COLOR_BLACK   = 0x00  # R=0, G=0, B=0
  COLOR_WHITE   = 0xFF  # R=7, G=7, B=3
  COLOR_RED     = 0xE0  # R=7, G=0, B=0
  COLOR_GREEN   = 0x1C  # R=0, G=7, B=0
  COLOR_BLUE    = 0x03  # R=0, G=0, B=3
  COLOR_YELLOW  = 0xFC  # R=7, G=7, B=0
  COLOR_CYAN    = 0x1F  # R=0, G=7, B=3
  COLOR_MAGENTA = 0xE3  # R=7, G=0, B=3
  COLOR_GRAY    = 0x6D  # R=3, G=3, B=1

  # Blend modes for blend_rect
  BLEND_ADD = 0  # Per-component saturating add
  BLEND_XOR = 1  # Per-pixel XOR

  # Currently selected font and text size. Tracked here (not on the WROVER
  # side) so the window frame can save and restore the app's choice
  # without an extra round trip.
  attr_reader :current_font, :current_text_size

  # Canvas dimensions captured at construction time (the whole canvas: for
  # an app's window, frame included).
  attr_reader :canvas_width, :canvas_height
  # The canvas, the drawing origin and the size of the area it starts are
  # the C side's (canvas_id, origin_x, origin_y, area_width, area_height, on
  # the app boundary). Every coordinate a draw call takes is from that
  # origin, which the firmware adds: the app's @gfx starts at the top-left
  # of the area the app owns (inside the frame), anything else at the
  # canvas's (doc/codebase_tidy T4).

  # Pixel metrics for the fonts currently supported by the graphics
  # backend (LovyanGFX on the WROVER side). All supported fonts are
  # fixed-pitch, so width and height per glyph are constants.
  #   :default      Font0 (6x8 ASCII)
  #   [:ja, 8]      misaki_8 (8x8, includes BMP CJK)
  #   [:ja, 10]     efontJA_10 (10x10)
  #   [:ja, 12]     efontJA_12 (12x12)
  # char_w is the full-width (CJK) cell, half_w the ASCII cell. Both :ja fonts
  # are dual width -- misaki draws ASCII at 4px and kanji at 8, efont at 6 and
  # 12 -- and treating ASCII as full width made every measurement of a mixed
  # string too wide, which is what places a menu label or a truncation point.
  #
  # kana_w is half-width katakana (U+FF61-U+FF9F) and is NOT simply half_w:
  # misaki has those glyphs and draws them in a half cell, efontJA_12 does not
  # and falls back to a full-width box. Measured on the simulator with
  # flash/app/test/ja_width.app.rb, "ｱｲｳｴｵ|": misaki 26px (5x4 + 6),
  # efont 66px (5x12 + 6) -- the same as five kanji.
  FONT_METRICS = {
    [:default]     => { char_w: 6,  half_w: 6, kana_w: 4,  line_h: 8  },
    [:ja, 8]       => { char_w: 8,  half_w: 4, kana_w: 4,  line_h: 8  },
    [:ja, 10]      => { char_w: 10, half_w: 5, kana_w: 10, line_h: 10 },
    [:ja, 12]      => { char_w: 12, half_w: 6, kana_w: 12, line_h: 12 },
    [:ja, 16]      => { char_w: 16, half_w: 8, kana_w: 16, line_h: 16 },
    # The bold cut is the same metal-width as the regular one: efont is
    # fixed-pitch and the bold is drawn in the same cell.
    [:ja_bold, 12] => { char_w: 12, half_w: 6, kana_w: 12, line_h: 12 },
  }

  # What each machine carries. Fonts live in the display's flash, so what can
  # be drawn is a property of the machine, not of the app. Both families
  # carry the same set today -- the three extra efont cuts (16, bold 12 and
  # 10) cost about 980KB on the WROVER, whose 2000K app partition keeps about
  # 190KB free with them in (doc/area512_compat/report/a4a.md) -- but Retro
  # is the one with no room to spare, so the two rows stay apart
  # and this is where a cut gets dropped if that changes. Dropping one here
  # means dropping it in the display too (FMRB_FONT_JA_EXTRA in
  # graphics_handler.cpp).
  #
  # An app names the font it wants and gets the nearest one this machine has;
  # set_font answers with what it actually selected, so a caller that cares --
  # one drawing its own bold, say -- can tell.
  #
  # The simulator follows the table of the family it stands in for, not what
  # LovyanGFX happens to have compiled in, so a deck checked in a Retro sim
  # looks like Retro.
  FONT_AVAILABLE = {
    "modern" => [[:default], [:ja, 8], [:ja, 10], [:ja, 12], [:ja, 16], [:ja_bold, 12]],
    "retro"  => [[:default], [:ja, 8], [:ja, 10], [:ja, 12], [:ja, 16], [:ja_bold, 12]],
  }

  # A build without the efontJA fonts (FMRB_FONT_JA=0, FmrbConst::FONT_JA is
  # false) has misaki 8 alone, whatever the family.
  FONT_AVAILABLE_NO_JA = [[:default], [:ja, 8]]

  # Nearest thing this machine has to the font asked for: a size it does not
  # carry falls back to 12 (or to misaki 8 when that is all there is), and a
  # bold it does not carry to the regular cut.
  def self.resolve_font(key)
    have = FONT_AVAILABLE[FmrbConst::HW_FAMILY] || FONT_AVAILABLE["retro"]
    have = FONT_AVAILABLE_NO_JA unless FmrbConst::FONT_JA
    return key if have.include?(key)
    family = key[0]
    if family == :ja_bold
      plain = [:ja, key[1]]
      return plain if have.include?(plain)
    end
    if family == :ja || family == :ja_bold
      return [:ja, 12] if have.include?([:ja, 12])
      return [:ja, 8] if have.include?([:ja, 8])
      return [:default]
    end
    [:default]
  end

  # Initialize graphics context
  # @param canvas_id [Integer] Canvas ID for this graphics instance
  # @param width [Integer] Canvas width (optional, for :center support)
  # @param height [Integer] Canvas height (optional, for :center support)
  def initialize(canvas_id, width: 0, height: 0)
    _init(canvas_id)
    _set_origin(0, 0, width, height)
    @canvas_width = width
    @canvas_height = height
    # LovyanGFX boots a fresh target with Font0 and text size 1.
    @current_font = [:default]
    @asked_font = [:default]
    @current_text_size = 1
  end

  # An extra canvas of the app (FmrbApp#create_canvas_gfx): how it was made,
  # which a checkpoint image carries to make it again (doc/checkpoint F3).
  def _extra_canvas(z_offset, transparent, key)
    @_extra = [z_offset, transparent, key]
    nil
  end

  # Select the font family for subsequent draw_text calls on this canvas.
  #
  # The font asked for may not be on this machine (see FONT_AVAILABLE), in
  # which case the nearest one is selected instead. Returns what was actually
  # selected as [family, size] (or [:default]), which is also what
  # text_width and font_height then measure.
  #
  # @param family [Symbol] :default (Font0 6x8 ASCII), :ja (Japanese) or
  #   :ja_bold (the bold cut of :ja)
  # @param size [Integer, nil] Pixel height. :ja has 8 (misaki), 10, 12 and
  #   16 (efontJA); :ja_bold has 12. Ignored for :default.
  def set_font(family, size = nil)
    asked = family == :default ? [:default] : [family, (size || 8)]
    key = FmrbGfx.resolve_font(asked)
    @asked_font = asked
    @current_font = key
    set_font_raw(key[0], key.length > 1 ? key[1] : 12)
    key
  end

  # The font last asked for with set_font, before this machine picked the
  # nearest it has (current_font). What the base saves and puts back around
  # the window frame, and what a moved app's font is picked from again on the
  # machine it lands on (doc/checkpoint/report/font_pct.md): passing through
  # a machine without the efontJA fonts must not leave [:ja, 8] behind. An
  # image written before this was kept has no @asked_font: current_font then.
  def _asked_font
    @asked_font || @current_font
  end

  # A moved app's canvas, bound again on this machine (FmrbApp's
  # _checkpoint_restored): its font picked again from what was asked for and
  # its text scale sent again (the display side starts this canvas afresh).
  def _checkpoint_font
    font = _asked_font
    set_font(*font) if font && font != [:default]
    size = @current_text_size
    set_text_size(size) if size && size != 1
    nil
  end

  # get_pixel, create_mask and delete_mask are on the boundary as they are
  # (generated in gfx.c; sig/fmrb_gfx.rbs).

  # export_frame(path) is on the boundary as it is (generated in gfx.c): it
  # writes what the last present showed to a file on the display side.

  # file_status, create_image and delete_image are on the boundary as they
  # are (generated in gfx.c).

  # Replace this canvas's composite region list. The compositor on the
  # graphics-audio side copies only the listed sub-rects each frame instead
  # of pushing the whole canvas; each region picks its own transparent /
  # opaque mode independently. Pass nil or [] to restore the default
  # full-area pushSprite path.
  #
  # Each region is a Hash:
  #   {
  #     src_x:, src_y:,        # source top-left within the canvas (optional;
  #                            #   defaults to dst_x / dst_y for the common
  #                            #   case where source == destination)
  #     dst_x:, dst_y:,        # destination offset relative to canvas origin
  #                            #   (defaults to 0, 0)
  #     w:, h:,                # region width / height in pixels
  #     transparent:           # true = per-pixel color-key compare,
  #                            #   false = opaque memcpy fast path
  #   }
  #
  # Up to 8 regions can be set in one call (graphics-audio buffer cap).
  def set_composite_regions(regions)
    if regions.nil? || regions.empty?
      set_composite_regions_raw([])
      return self
    end

    list = []
    regions.each do |r|
      dst_x = r[:dst_x] || 0
      dst_y = r[:dst_y] || 0
      list << { src_x: r[:src_x] || dst_x, src_y: r[:src_y] || dst_y, dst_x: dst_x, dst_y: dst_y,
                w: r[:w] || 0, h: r[:h] || 0, transparent: r[:transparent] ? true : false }
    end
    set_composite_regions_raw(list)
    self
  end

  # set_viewport / clear_viewport (Modern only: the hardware scroll register,
  # the canvas addressed as a torus) and set_sprite_clip / clear_sprite_clip
  # (sprite coordinates, from the drawing origin) are on the boundary as they
  # are (generated in gfx.c; sig/fmrb_gfx.rbs has their help).

  # present([x, y]), the wrapper of present_raw, is a C method (gfx.c): an
  # app calls it every frame (doc/app_boundary, decided after W4b-1).

  # Play a file of concatenated JPEG frames into this canvas at (x, y).
  # Modern (Tab5) only; returns nil anywhere else, so callers can fall back.
  # Whatever the app drew elsewhere on the canvas stays; do not draw inside
  # the picture rect while it plays.
  def video_open(path, x: 0, y: 0, fps: 15, loop: false)
    info = video_open_raw(path, x, y, fps, loop ? true : false)
    return nil if info.nil?
    FmrbVideo.new(self, info[:width], info[:height])
  end
end
