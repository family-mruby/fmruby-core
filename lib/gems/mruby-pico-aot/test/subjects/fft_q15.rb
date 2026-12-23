# The Q15 FFT of picoruby-fmrb-fft (mrblib/fft_core_q15.rb), copied for the
# tests with the marks and the types added. What else had to change is marked
# CHANGED.
class FftCoreQ15
  # @rbs @n: int32
  # @rbs @half: int32
  # @rbs @window: Array[int32]
  # @rbs @cos: Array[int32]
  # @rbs @sin: Array[int32]
  # @rbs @rev: Array[int32]
  # @rbs @re: Array[int32]
  # @rbs @im: Array[int32]
  # @rbs @samples: Array[int32]

  def initialize(n)
    pi = 3.141592653589793
    @n = n
    @half = n / 2

    @window = []
    @cos = []
    @sin = []
    @rev = []
    @re = []
    @im = []
    @samples = []

    # Tables are built in float and truncated once, here, outside anything that
    # is timed -- the same thing the C version does, with the same expression,
    # so the two tables come out bit for bit identical.
    i = 0
    while i < n
      w = (0.5 - 0.5 * Math.cos(2.0 * pi * i / n)) * 32768.0
      w = 32767.0 if w > 32767.0
      @window << w.to_i
      @re << 0
      @im << 0
      @samples << 0
      i += 1
    end

    k = 0
    while k < @half
      a = -2.0 * pi * k / n
      c = Math.cos(a) * 32768.0
      s = Math.sin(a) * 32768.0
      c = 32767.0 if c > 32767.0
      c = -32767.0 if c < -32767.0
      s = 32767.0 if s > 32767.0
      s = -32767.0 if s < -32767.0
      @cos << c.to_i
      @sin << s.to_i
      k += 1
    end

    bits = 0
    bits += 1 while (1 << bits) < n
    i = 0
    while i < n
      r = 0
      v = i
      b = 0
      while b < bits
        r = (r << 1) | (v & 1)
        v >>= 1
        b += 1
      end
      @rev << r
      i += 1
    end
  end

  def size
    @n
  end

  # Decode n little-endian int16 samples out of a byte String, outside the
  # timed loop -- the C baseline is handed an int16 array.
  # @native
  #: (String) -> void
  def load(bytes)
    n = @n
    samples = @samples
    i = 0
    while i < n
      lo = bytes.getbyte(i * 2)
      hi = bytes.getbyte(i * 2 + 1)
      # CHANGED: "lo = 0 if lo.nil?" and the same for hi are gone (nil)
      v = lo | (hi << 8)
      v -= 65536 if v >= 32768
      samples[i] = v
      i += 1
    end
    # CHANGED: the nil that was here is gone
  end

  # One transform of the loaded samples, in place. Integers only.
  # @native
  #: () -> void
  def forward
    n = @n
    re = @re
    im = @im
    rev = @rev
    win = @window
    samples = @samples
    cos = @cos
    sin = @sin

    i = 0
    while i < n
      r = rev[i]
      re[r] = (samples[i] * win[i]) >> 15
      im[r] = 0
      i += 1
    end

    len = 2
    while len <= n
      half = len >> 1
      step = n / len
      i = 0
      while i < n
        k = 0
        j = 0
        while j < half
          wr = cos[k]
          wi = sin[k]
          a = i + j
          b = a + half
          rb = re[b]
          ib = im[b]
          tr = (rb * wr - ib * wi) >> 15
          ti = (rb * wi + ib * wr) >> 15
          ra = re[a]
          ia = im[a]
          # The >> 1 that keeps the transform inside int16 -- see the header.
          re[b] = (ra - tr) >> 1
          im[b] = (ia - ti) >> 1
          re[a] = (ra + tr) >> 1
          im[a] = (ia + ti) >> 1
          k += step
          j += 1
        end
        i += len
      end
      len = len << 1
    end
    # CHANGED: the nil that was here is gone
  end

  # Run the transform `iters` times, the repetition inside the measured region
  # exactly as fft_core.rb and the C baseline do it.
  # @native
  #: (int32) -> void
  def run(iters)
    i = 0
    while i < iters
      forward
      i += 1
    end
    # CHANGED: the nil that was here is gone
  end

  # Integer square root, Newton's method. Only ever called on the magnitudes,
  # which is outside the timed region -- it is here so that no part of this
  # file needs a float, not because its speed matters.
  # @native
  #: (int32) -> int32
  def isqrt(v)
    return 0 if v <= 0
    x = v
    y = (x + 1) >> 1
    while y < x
      x = y
      y = (x + v / x) >> 1
    end
    x
  end

  # n/2 magnitudes as little-endian int16. The per-stage shifts already divided
  # by n, so the float version's 2/n scaling is just a doubling here.
  # CHANGED: split in two. A native method cannot make a String or return one.
  def magnitudes_bytes
    out = "\x00" * (@half * 2)
    magnitudes_into(out)
    out
  end

  # @native
  #: (String) -> void
  def magnitudes_into(out)
    half = @half
    re = @re
    im = @im
    i = 0
    while i < half
      r = re[i]
      m = im[i]
      v = 2 * isqrt(r * r + m * m)
      v = 32767 if v > 32767
      out.setbyte(i * 2, v & 0xFF)
      out.setbyte(i * 2 + 1, (v >> 8) & 0xFF)
      i += 1
    end
  end
end
