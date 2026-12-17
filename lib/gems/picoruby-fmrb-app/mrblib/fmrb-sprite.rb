# SpriteImage and SpriteInstance are Ruby wrappers over FmrbGfx's functions
# on the app boundary (create_sprite_image, move_sprite ...; sig/fmrb_gfx.rbs),
# which keep the numbers. The same file is spliced into the Spinel programs
# (tools/spinel/gen_app_combined.rb).

# The sprite limits of this machine's family (fmrb_link_protocol.h, where the
# display sides take theirs): images on the whole machine, frames of one
# instance. The simulator takes those of the machine it stands in for.
module FmrbSpriteLimits
  MODERN = FmrbConst::HW_FAMILY == "modern"
  FAMILY = MODERN ? "Modern" : "Retro"
  MAX_IMAGES = MODERN ? 256 : 64
  MAX_FRAMES = MODERN ? 16 : 8
end

# SpriteImage - Sprite image buffer (reusable pixel data)
# Tied to a parent FmrbGfx instance. Destroyed when #destroy is called or GC'd.
class SpriteImage
  attr_reader :id, :width, :height

  # @param gfx [FmrbGfx] Parent graphics context
  # @param width [Integer] Image width in pixels
  # @param height [Integer] Image height in pixels
  # @param transparent_color [Integer] RGB332 color key (default: 0 = black)
  # @param use_transparent [Boolean] Enable color-key transparency
  def initialize(gfx, width:, height:, transparent_color: 0, use_transparent: false)
    @gfx = gfx
    @width = width
    @height = height
    @transparent_color = transparent_color
    @use_transparent = use_transparent ? true : false
    @id = nil
    begin
      @id = gfx.create_sprite_image(width, height, transparent_color,
                                    @use_transparent)
    rescue RuntimeError
      # The display side answers 0 both for a full table and for no memory.
      raise RuntimeError.new("sprite image #{width}x#{height} not made: at most #{FmrbSpriteLimits::MAX_IMAGES} images on the machine (#{FmrbSpriteLimits::FAMILY}), or no memory")
    end
  end

  # The colour key: which RGB332 colour is left out where this image is
  # placed, stamped or masked (transparent_color), and whether there is one.
  attr_reader :transparent_color

  def use_transparent?
    @use_transparent
  end

  # Change the colour key after the image was made: color is left out from
  # now on (use false: every pixel is drawn). Rides the drawing commands, so
  # a draw_tile asked for earlier still uses the old key.
  def set_transparent(color, use = true)
    @transparent_color = color
    @use_transparent = use ? true : false
    @gfx.set_sprite_image_transparent(@id, color, @use_transparent)
    self
  end

  # Set this image as drawing target.
  # After calling this, FmrbGfx draw methods (fill_rect, draw_circle, etc.)
  # will draw onto this sprite image. Only this app's canvas is redirected:
  # other apps keep drawing on their own canvases meanwhile.
  def set_target
    @gfx.set_sprite_image_target(@id)
  end

  # Reset drawing target back to the canvas
  def reset_target
    @gfx.set_sprite_image_target(0)
  end

  # Draw onto this sprite image with a block
  def draw
    set_target
    yield @gfx if block_given?
    reset_target
  end

  # Load a picture (a PNG, or an 8-bit RGB332 BMP) into this sprite image
  # (fast: decoded on the graphics side; the name is from the BMP-only days)
  def load_bmp(path)
    @gfx.load_sprite_image(@id, path)
  end

  # Write RGB332 pixels (a String of width * height bytes, top row first)
  # into this image, or into the part x:, y:, width:, height: names. No file
  # is involved; the bytes travel with the drawing commands.
  def write_pixels(pixels, x: 0, y: 0, width: nil, height: nil)
    w = width || @width
    h = height || @height
    @gfx.write_sprite_image(@id, x, y, w, h, pixels)
  end

  # Destroy this sprite image and free resources
  def destroy
    return unless @id
    begin
      @gfx.delete_sprite_image(@id)
    rescue RuntimeError
      # The FmrbGfx went first (FmrbApp#destroy runs on_destroy after it):
      # the image goes with the app's canvas.
    end
    @id = nil
  end

  # In an app started from a checkpoint image (FmrbApp#_checkpoint_restored):
  # the id was the writing program's.
  def _checkpoint_forget
    @id = nil
  end
end

# SpriteInstance - Sprite placement (position, animation, visibility)
# References one or more SpriteImage frames for animation.
class SpriteInstance
  # x, y: window-local position. width, height: the first frame's size.
  # z: the stacking order (a larger z is nearer).
  attr_reader :id, :x, :y, :z, :width, :height

  # @param gfx [FmrbGfx] Parent graphics context
  # @param images [SpriteImage, Array<SpriteImage>] Single image or animation frames
  # @param x [Integer] Window-local X position
  # @param y [Integer] Window-local Y position
  # @param z [Integer] Z-order within window (default: 0)
  def initialize(gfx, images, x:, y:, z: 0)
    @gfx = gfx
    image_list = images.is_a?(Array) ? images : [images]
    n = image_list.size
    if n > FmrbSpriteLimits::MAX_FRAMES
      raise ArgumentError.new("frame_count #{n} > #{FmrbSpriteLimits::MAX_FRAMES} (#{FmrbSpriteLimits::FAMILY})")
    end
    image_ids = image_list.map { |img| img.id }
    @id = gfx.create_sprite_instance(image_ids, x, y, z)
    @x = x
    @y = y
    @z = z
    @width = image_list[0].width
    @height = image_list[0].height
    @visible = true
    # @source_rect, @image_w/@image_h (source_rect=) and @_hit/@_hit_mask
    # (_hit_mark: FmrbApp#add_hit_sprite marks a sprite as part of a frameless
    # window's hit shape, doc/frameless_window/ W3b) are set only when used;
    # unset they read as nil.
  end

  # Move sprite to new position
  def move(x, y)
    @x = x
    @y = y
    @gfx.move_sprite(@id, x, y)
    FmrbApp._hit_sprite_place(@id, x, y, @visible ? 1 : 0) if @_hit && @id
  end

  # Set visibility
  def visible=(v)
    @visible = v ? true : false
    @gfx.set_sprite_visible(@id, v)
    FmrbApp._hit_sprite_place(@id, @x, @y, @visible ? 1 : 0) if @_hit && @id
  end

  def visible?
    @visible
  end

  # Set animation frame index
  def frame=(index)
    @gfx.set_sprite_frame(@id, index)
  end

  # Show only the rect [x, y, w, h] of the current frame's image (cut to the
  # image), or the whole image again with nil. width/height follow the rect.
  def source_rect=(rect)
    if rect
      # The whole image's size, kept from the first rect on: an instance
      # that never has one carries no ivars for it (each ivar is a slot in
      # every instance, and the desktop's launcher keeps one per icon).
      unless @source_rect
        @image_w = @width
        @image_h = @height
      end
      @source_rect = rect
      @width = rect[2]
      @height = rect[3]
      @gfx.set_sprite_source(@id, rect[0], rect[1], rect[2], rect[3])
    else
      if @source_rect
        @source_rect = nil
        @width = @image_w
        @height = @image_h
      end
      @gfx.set_sprite_source(@id, 0, 0, 0, 0)
    end
  end

  attr_reader :source_rect

  # Change the stacking order (a larger z is nearer) from the next present.
  # The order among sprites of the same z is not defined.
  def z=(z)
    @gfx.set_sprite_z(@id, z)
    @z = z
  end

  # Destroy this sprite instance
  def destroy
    return unless @id
    FmrbApp._hit_sprite_place(@id, @x, @y, 0) if @_hit
    begin
      @gfx.delete_sprite_instance(@id)
    rescue RuntimeError
      # The FmrbGfx went first (on_destroy runs after it): the sprite goes
      # with the app's canvas.
    end
    @id = nil
  end

  # FmrbApp#add_hit_sprite / #remove_hit_sprite.
  def _hit_mark(on, mask)
    @_hit = on
    @_hit_mask = mask
  end

  def _hit_mask
    @_hit_mask
  end

  # In an app started from a checkpoint image (FmrbApp#_checkpoint_restored):
  # the id was the writing program's.
  def _checkpoint_forget
    @id = nil
  end
end
