# The marked methods of binding_test.rb
module Game
  class Ship
    # @rbs @x: Array[int32]
    # @rbs @f: Array[float32]
    # @rbs @on: Array[bool]
    # @rbs @s: String
    # @rbs @n: int32
    # @rbs @big: int64
    # @rbs @v: float32
    # @rbs @b: bool

    def initialize
      @x = [1, 2, 3]
      @f = [0.5, 1, 2.25]
      @on = [true, false]
      @s = "abc"
      @n = 10
      @big = 2**40
      @v = 0.1
      @b = false
    end
    attr_accessor :x, :f, :on, :s, :n, :big, :v, :b

    def ruby_nop
    end

    # @native
    #: () -> void
    def nop
    end

    # @native
    #: (int32, Array[int32]) -> int32
    def step(k, a)
      i = 0
      while i < a.size
        a[i] += k
        i += 1
      end
      @n += a.size
      @x[0] = @n
      @n * 2
    end

    # @native
    #: () -> Array[int32]
    def give
      @x[1] += 1
      @x
    end

    # @native
    #: (String, bool) -> String
    def pick(t, own)
      return @s if own
      t.setbyte(0, 90)
      t
    end

    # @native
    #: (float32) -> float32
    def scale(k)
      i = 0
      while i < @f.size
        @f[i] *= k
        i += 1
      end
      @v = @v * k
    end

    # @native
    #: () -> void
    def read_only
      @v
    end

    # @native
    #: (Array[int32], Array[int32]) -> int32
    def two(a, b)
      a[0] = 7
      b[1] = a[0] + b[0]
      a[1]
    end

    # @native
    #: () -> bool
    def flip
      @on[0] = !@on[0]
      @b = @on[0] || @on[1]
    end

    # @native
    #: (int32) -> int32
    def forever(n)
      @n = n
      @x[0] = 99
      while true
        @n = (@n + 1) & 0xffff
      end
      1
    end

    # @native
    #: (int32) -> int32
    def range(k)
      @x[0] = 55
      @n = 5
      z = @n * k * 1000000
      z
    end

    # @native
    #: (int32, int32) -> int32
    def div(a, b)
      a / b
    end

    # @native
    #: (float32) -> int32
    def to_int(a)
      a.to_i
    end

    # @native
    #: (float32) -> float32
    def root(a)
      Math.sqrt(a)
    end

    # @native
    #: (int64) -> int64
    def wide(a)
      a * a
    end

    # @native
    #: (int32) -> int32
    def at(i)
      @x[i]
    end

    # @native
    #: (int32) -> int32
    def outer(k)
      inner(k) + inner(k + 1)
    end

    # @native
    #: (float32, float32) -> float32
    def cancel(a, b)
      @f[0] = (a + b) - a
    end

    # @native
    #: (float32, int32) -> float32
    def half(a, k)
      a / 2 + k / 2
    end

    # What the functions of paot_fns do
    # @native
    #: (float32, float32, int64) -> float32
    def by_table(a, b, w)
      @f[0] = a % b
      @f[1] = w / 1_000_003 % -7
      @f[2] = w
      (@f[0] * 1.0e12).to_i.to_f + @f[2]
    end

    # @native
    #: (Array[int32]) -> int32
    def grows(a)
      a[a.size] = 1
      1
    end

    private

    # @native
    #: (int32) -> int32
    def inner(k)
      @n += k
      @x[0] += @n
      @n
    end

    # @native
    #: () -> int32
    def hidden
      @n
    end

    protected

    # @native
    #: () -> int32
    def guarded
      @n
    end
  end
end

# @native
#: (int32) -> int32
def top(a)
  a + 1
end

class NotThere
  # @native
  #: () -> int32
  def m
    1
  end
end

class Moved
  # @native
  #: (int32) -> int32
  def moved(a)
    a
  end
end

class Base
  # @native
  #: () -> int32
  def who
    1
  end

  # @native
  #: (int32) -> int32
  def args(a)
    a
  end

  # @native
  #: () -> int32
  def gone
    1
  end
end
