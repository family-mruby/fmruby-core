# The flying debris of the game Vector Wing (family-mruby-apps), copied for the
# tests: only the marks and the types are added, nothing else had to change.
class Debris
  DEBRIS = 160
  # @rbs @d: Array[int32]
  # @rbs @dfirst: int32
  # @rbs @dcount: int32
  # @rbs @ground: bool

  # The lines fly, fall a little (not in space) and turn (half of them
  # about z, half about x).
  # @native
  #: () -> void
  def move_debris
    d = @d
    while @dcount > 0 && d[@dfirst * 10 + 9] <= 0    # the oldest are gone
      @dfirst = (@dfirst + 1) % DEBRIS
      @dcount -= 1
    end
    fall = @ground ? 1 : 0
    s = @dfirst
    n = @dcount
    while n > 0
      k = s * 10
      life = d[k + 9]
      if life > 0
        d[k] += d[k + 3]
        d[k + 1] += d[k + 4]
        d[k + 2] += d[k + 5]
        d[k + 4] -= fall
        hy = d[k + 7]
        if (s & 1) == 1
          hz = d[k + 8]
          d[k + 7] = (hy * 250 - hz * 56) / 256
          d[k + 8] = (hy * 56 + hz * 250) / 256
        else
          hx = d[k + 6]
          d[k + 6] = (hx * 250 - hy * 56) / 256
          d[k + 7] = (hx * 56 + hy * 250) / 256
        end
        d[k + 9] = life - 1
      end
      s = (s + 1) % DEBRIS
      n -= 1
    end
  end

  # A colour (RGB 3-3-2) darkened to level/11.
  # @native
  #: (int32, int32) -> int32
  def dim(c, level)
    r = (c >> 5) * level / 11
    gr = ((c >> 2) & 7) * level / 11
    b = (c & 3) * level / 11
    (r << 5) | (gr << 2) | b
  end
end
