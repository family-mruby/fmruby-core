# Handle for a motion-JPEG file being played into a canvas (FmrbGfx#video_open).
# One player exists at a time, so every instance talks to the same one, through
# FmrbGfx.video_control / video_status (the app boundary; they need no FmrbGfx,
# so a handle still stops the player from on_destroy, after the app's FmrbGfx
# has gone). The state is the protocol's number:
#   0 idle / 1 playing / 2 paused / 3 finished
#
# One file for both bases: the mruby gem loads it with the rest of mrblib, the
# Spinel apps through tools/spinel/gen_app_combined.rb.
class FmrbVideo
  def initialize(gfx, width, height)
    @gfx = gfx
    @width = width
    @height = height
  end

  def width
    @width
  end

  def height
    @height
  end

  def play
    FmrbGfx.video_control(:play)
    self
  end

  def pause
    FmrbGfx.video_control(:pause)
    self
  end

  # Stops and releases the file. The canvas keeps the last frame drawn.
  def stop
    FmrbGfx.video_control(:stop)
    self
  end

  def rewind
    FmrbGfx.video_control(:rewind)
    self
  end

  # {state:, shown:, dropped:} or nil
  def status
    FmrbGfx.video_status
  end

  def playing?
    st = FmrbGfx.video_status
    st ? st[:state] == 1 : false
  end

  def finished?
    st = FmrbGfx.video_status
    st ? st[:state] == 3 : false
  end
end
