# SpriteImage and SpriteInstance are Ruby wrappers over FmrbGfx's functions
# on the app boundary (create_sprite_image, move_sprite ...; sig/fmrb_gfx.rbs),
# which keep the numbers. The same file is spliced into the Spinel programs
# (tools/spinel/gen_app_combined.rb).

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
    @id = gfx.create_sprite_image(width, height, transparent_color,
                                  @use_transparent)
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
  attr_reader :id, :x, :y, :width, :height

  # @param gfx [FmrbGfx] Parent graphics context
  # @param images [SpriteImage, Array<SpriteImage>] Single image or animation frames
  # @param x [Integer] Window-local X position
  # @param y [Integer] Window-local Y position
  # @param z [Integer] Z-order within window (default: 0)
  def initialize(gfx, images, x:, y:, z: 0)
    @gfx = gfx
    image_list = images.is_a?(Array) ? images : [images]
    image_ids = image_list.map { |img| img.id }
    @id = gfx.create_sprite_instance(image_ids, x, y, z)
    @x = x
    @y = y
    @width = image_list[0].width
    @height = image_list[0].height
    @visible = true
    # Marked by FmrbApp#add_hit_sprite: part of a frameless window's hit
    # shape, moved along with the sprite (doc/frameless_window/ W3b).
    @_hit = false
    @_hit_mask = nil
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
