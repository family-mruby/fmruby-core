# Runs in CRuby and in mruby, before the code under test: prints outcomes in
# the form of test/driver.c, and the checked arithmetic of the "model"
# programs of test/fuzz.rb (what language.md says, written in plain Ruby).
# No Regexp, pack or format: mruby's core has none of them.

I32 = [-2147483648, 2147483647]
U32 = [0, 4294967295]
I64 = [-9223372036854775807 - 1, 9223372036854775807]

# mruby raises for 0 >> -2**63, where CRuby and the native code give 0
begin
  0 >> I64[0]
rescue RangeError
  class Integer
    alias paot_shr >>
    def >>(n)
      self == 0 ? 0 : paot_shr(n)
    end
  end
end

unless Object.const_defined?(:Math)
  module Math
    # rounded to float32 afterwards, so pow's last bit does not matter
    def self.sqrt(x)
      x ** 0.5
    end
  end
end

class PaotError < StandardError
  attr_reader :kind, :line, :value
  def initialize(kind, line, value)
    super(kind)
    @kind = kind
    @line = line
    @value = value
  end
end

module T
  # ---- printing
  def self.float(d)
    return "fnan" if d != d
    return "finf" if d == 1.0 / 0.0
    return "f-inf" if d == -1.0 / 0.0
    return 1.0 / d < 0 ? "f-0" : "f0" if d == 0.0
    e = 0
    a = d < 0 ? -d : d
    while a >= 9007199254740992.0
      a /= 2.0
      e += 1
    end
    while a < 4503599627370496.0
      a *= 2.0
      e -= 1
    end
    "f#{d < 0 ? "-" : ""}#{a.to_i}p#{e}"
  end

  def self.show(v)
    case v
    when nil then "N"
    when true then "T"
    when false then "F"
    when Integer then "i#{v}"
    when Float then float(v)
    else "o"
    end
  end

  def self.show_obj(o)
    if o.is_a?(String)
      a = []
      i = 0
      while i < o.bytesize
        a << o.getbyte(i).to_s
        i += 1
      end
      "[" + a.join(",") + "]"
    else
      "[" + o.map { |v| show(v) }.join(",") + "]"
    end
  end

  def self.str(bytes)
    s = "\0" * bytes.size
    i = 0
    while i < bytes.size
      s.setbyte(i, bytes[i])
      i += 1
    end
    s
  end

  # void: the result is not looked at (native code gives nil)
  # an array or a String as a result: which of the objects given
  def self.which(r, objs)
    i = 0
    while i < objs.size
      return "o#{i}" if objs[i].equal?(r)
      i += 1
    end
    "o?"
  end
  def self.run(id, void, me, ivars, objs)
    me.paot_set(ivars)
    begin
      r = yield me
      out = "ok " + (void ? "N" : r.is_a?(Array) || r.is_a?(String) ? which(r, objs) : show(r))
    rescue PaotError => e
      out = "err #{e.kind} #{e.line} #{e.value}"
    rescue StandardError => e
      out = "raise #{e.class}"
    end
    print id.to_s + " " + out + " |" + me.paot_get.map { |v| " " + show(v) }.join("") +
          " |" + objs.map { |o| " " + show_obj(o) }.join("") + "\n"
  end

  # ---- the model's arithmetic. l = line
  def self.err(kind, l, v = 0)
    raise PaotError.new(kind, l, v)
  end

  def self.wide(v, l)
    err("RangeError", l) if v > I64[1] || v < I64[0]
    v
  end

  # mruby raises RangeError by itself where CRuby goes on to a bignum
  def self.op(o, a, b, l)
    if o == :/ || o == :%
      err("ZeroDivisionError", l) if b == 0
    end
    begin
      r = case o
          when :+ then a + b
          when :- then a - b
          when :* then a * b
          when :/ then a / b
          when :% then a % b
          when :& then a & b
          when :| then a | b
          when :^ then a ^ b
          when :<<
            if a == 0 then 0
            elsif b > 63 then err("RangeError", l)
            elsif b < -63 then a < 0 ? -1 : 0
            else a << b
            end
          when :>>
            if a == 0 then 0
            elsif b < -63 then err("RangeError", l)
            elsif b > 63 then a < 0 ? -1 : 0
            else a >> b
            end
          end
    rescue RangeError
      err("RangeError", l)
    end
    wide(r, l)
  end

  def self.neg(a, l)
    op(:-, 0, a, l)
  end

  def self.abs(a, l)
    a < 0 ? op(:-, 0, a, l) : a
  end

  # The value as put into a place of type t (:i32, :u32, :i64 or :f32)
  def self.fit(t, v, l)
    return f(v) if t == :f32
    r = t == :i32 ? I32 : t == :u32 ? U32 : I64
    err("RangeError", l, v) if v < r[0] || v > r[1]
    v
  end

  def self.rd(t, a, i, l)
    n = a.is_a?(String) ? a.bytesize : a.size
    err("IndexError", l, i) if i >= n || i < -n
    return a.getbyte(i) if a.is_a?(String)
    v = a[i]
    if t == :bool
      err("TypeError", l, i) unless v == true || v == false
      return v
    end
    err("TypeError", l, i) unless v.is_a?(Integer) || (t == :f32 && v.is_a?(Float))
    fit(t, v, l)
  end

  def self.wr(t, a, i, v, l)
    n = a.is_a?(String) ? a.bytesize : a.size
    v = fit(t, v, l) unless a.is_a?(String) || t == :bool
    err("IndexError", l, i) if i >= n || i < -n
    a.is_a?(String) ? a.setbyte(i, v & 255) : a[i] = v
    v
  end

  # ---- float32: the nearest single, as a double
  def self.f(x)
    if x.is_a?(Integer)
      big = 1
      while x > 9007199254740992 || x < -9007199254740992
        x = (x >> 1) | (x & 1)       # keeps "not exact" in the last bit
        big *= 2
      end
      return round32(x.to_f) * big
    end
    round32(x)
  end

  def self.round32(x)
    return x if x != x || x == 0.0 || x - x != 0.0
    a = x < 0 ? -x : x
    return x * (1.0 / 0.0) if a >= 3.4028235677973366e+38
    if a < 1.1754943508222875e-38
      t = 9.466330862652142e-30      # 1.5 * 2**(52 - 149)
      return (x + t) - t == 0.0 ? x * 0.0 : (x + t) - t
    end
    c = x * 536870913.0
    c - (c - x)
  end

  def self.fop(o, a, b, l)
    a = f(a)
    b = f(b)
    err("ZeroDivisionError", l) if o == :% && b == 0.0
    r = case o
        when :+ then a + b
        when :- then a - b
        when :* then a * b
        when :/ then b == 0.0 && a == 0.0 ? 0.0 / 0.0 : a / b
        when :%
          m = a % b
          m == 0.0 ? 0.0 : m
        end
    round32(r)
  end

  def self.to_i(x, l)
    err("FloatDomainError", l) if x != x || x - x != 0.0
    err("RangeError", l) if x >= 9223372036854775808.0 || x < -9223372036854775808.0
    x.to_i
  end

  def self.sqrt(x, l)
    x = f(x)
    err("Math::DomainError", l) if x < 0
    return x if x == 0                # -0.0 stays, as in mruby; CRuby gives 0.0
    round32(Math.sqrt(x))
  end

  def self.same(a, b)
    float(f(a)) == float(b)
  end
end
