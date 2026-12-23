# Random methods. Each is written twice: as the native method, and as a
# "model" in plain Ruby where every rule of language.md is a call of
# test/prelude.rb (widths at every store, 64 bits inside, errors with their
# line, float32 rounding). Then
#   C == model in CRuby == model in mruby          always
#   C made with --no-opt == model               always
#   the machine code of both CPUs == C          the methods it is made for
#   C == the method itself in CRuby and mruby      when C ends well and the
#                                                  method has no floats
# where == is the result or the error with line and value, the ivars, and
# every array.
#
#   PAOT_FUZZ=n  number of methods (1600), PAOT_SEED=n  (1)
class Fuzz
  INTS = [0, 1, -1, 2, 3, -3, 7, 10, 255, 256, 1000, -1000, 32767, 32768, 65535, 65536, 46340, 46341, -46341,
          2**31 - 1, -2**31, 2**31, -2**31 - 1, 2**32 - 1, 2**32, 2**33 + 5, 2**53 + 1, 2**62, 2**63 - 1, -2**63].freeze
  FLOATS = [0.0, 1.0, -1.0, 0.5, 0.1, -2.75, 3.25, 100.0, 1.0e10, 1.0e-3, 2147483648.0, 16777217.0, 3.0e38, 1.0e-40].freeze
  SPECIAL = [-0.0, Float::NAN, Float::INFINITY, -Float::INFINITY, 1.0e39, 9.3e18, -2147483648.0].freeze      # only as inputs
  CMP = %w[== != < <= > >=].freeze
  IVARS = { "@i" => :i32, "@u" => :u32, "@w" => :i64, "@f" => :f32, "@b" => :bool }.freeze
  ARRAYS = { "@a" => :i32, "@l" => :i64, "@g" => :f32, "@t" => :bool }.freeze
  NAMES = { i32: "int32", u32: "uint32", i64: "int64", f32: "float32", bool: "bool" }.freeze
  Method = Struct.new(:cls, :floats, :params, :void, :small, keyword_init: true)
  attr_reader :native, :model, :methods

  def initialize(seed, n, base)
    @r = Random.new(seed)
    @native = []
    @model = []
    @methods = []
    n.times { |i| one("F#{base + i}") }
  end

  def pick(a) = a[@r.rand(a.size)]
  def chance(p) = @r.rand < p
  def line = @native.size + 1
  def out(native, model = native) = (@native << native; @model << model)

  def lit(v) = v == -2**63 ? "(-9223372036854775807 - 1)" : v < 0 ? "(#{v})" : v.to_s

  # ---- expressions: [native, model]
  def int(d)
    l = line
    if d <= 0 || chance(0.15)
      case @r.rand(10)
      when 0 then return [lit(v = pick(INTS)), lit(v)]
      when 1..3 then return [lit(v = @r.rand(-20..20)), lit(v)]
      when 4..6 then return [v = pick(vars(:int)), v]
      when 7 then return [v = pick(%w[@i @u @w]), v]
      when 8 then return [v = pick(%w[@a.size @l.length K]), v]
      else
        t = pick(%w[@a @l])
        i = @r.rand(-4..3)
        return ["#{t}[#{i}]", "T.rd(:#{ARRAYS[t]}, #{t}, #{i}, #{l})"]
      end
    end
    case @r.rand(24)
    when 0..12
      op = pick(%w[+ + - - * * / % & | ^])
      (a, x), (b, y) = int(d - 1), int(d - 1)
      ["(#{a} #{op} #{b})", "T.op(:#{op}, #{x}, #{y}, #{l})"]
    when 13, 14
      op = pick(%w[<< >>])
      a, x = int(d - 1)
      b, y = chance(0.7) ? [n = pick([0, 1, 2, 5, 8, 15, 16, 31, 32, 33, 40, 62, 63, 64, 100, -1, -5, -70]).then { |v| lit(v) }, n] : int(0)
      ["(#{a} #{op} #{b})", "T.op(:#{op}, #{x}, #{y}, #{l})"]
    when 15
      a, x = int(d - 1)
      a = "(#{a})" if a =~ /\A\d/       # -5.abs is (-5).abs
      ["(-#{a})", "T.neg(#{x}, #{l})"]
    when 16
      a, x = int(d - 1)
      ["(~#{a})", "(~#{x})"]
    when 17
      a, x = int(d - 1)
      ["#{a}.abs", "T.abs(#{x}, #{l})"]
    when 18
      i, y = index(d)
      t = pick(%w[@a @l @s])
      return ["@s.getbyte(#{i})", "T.rd(:i32, @s, #{y}, #{l})"] if t == "@s"
      ["#{t}[#{i}]", "T.rd(:#{ARRAYS[t]}, #{t}, #{y}, #{l})"]
    when 19
      (c, z), (a, x), (b, y) = cond(d - 1), int(d - 1), int(d - 1)
      ["(#{c} ? #{a} : #{b})", "(#{z} ? #{x} : #{y})"]
    when 20
      return int(d - 1) if @in_helper || !@float_ok
      a, x = flt(d - 1)
      ["#{a}.to_i", "T.to_i(#{x}, #{l})"]
    when 21
      return int(d - 1) if @in_helper || @helper.nil?
      (a, x), (b, y) = int(d - 1), int(d - 1)
      ["h(#{a}, #{b})", "h_c(#{x}, #{y}, #{l})"]
    else
      return int(d - 1) if chance(0.5)
      v = pick(vars(:int).grep(/^[vuw]\d/) + ["@i"])
      t = @types[v] || IVARS[v]
      a, x = int(d - 1)
      ["(#{v} = #{a})", "(#{v} = T.fit(:#{t}, #{x}, #{l}))"]
    end
  end

  # An index made of a counting loop's variables; they are small or fail
  def counted
    k, m = @count
    e = pick(["#{k}", "#{k}", "#{k} + 1", "#{k} - 1", "3 - #{k}", "#{k} * 2", "(#{k} << 1) + 1", "#{k} >> 1", "#{m}", "#{m}", "#{m} + 1",
              "#{k} + #{m}", "#{m} * 2 + 1", "#{k} - #{m}", "#{m} + #{k} - 1", "#{m} * -1", "#{k} * z1", "#{m} & 3"])
    l = line
    [e, e.include?("&") || e.include?(">") || e.include?("<") ? e : "T.fit(:i64, #{e}, #{l})"]
  end

  def index(d)
    return counted if @count && chance(0.75)
    case @r.rand(8)
    when 0..4
      a, x = int(d - 1)
      ["(#{a} & 3)", "(#{x} & 3)"]
    when 5, 6 then (v = @r.rand(-4..3).to_s; [v, v])
    else int(d - 1)
    end
  end

  def flt(d)
    l = line
    if d <= 0 || chance(0.2)
      case @r.rand(5)
      when 0, 1 then return [v = pick(FLOATS).to_s.then { |s| s.start_with?("-") ? "(#{s})" : s }, "T.f(#{v})"]
      when 2 then return [v = pick(vars(:f32) + ["@f"]), v]
      when 3 then return %w[@f @f]
      else
        i = @r.rand(-4..3)
        return ["@g[#{i}]", "T.rd(:f32, @g, #{i}, #{l})"]
      end
    end
    case @r.rand(12)
    when 0..6
      op = pick(%w[+ - * / %])
      a, x = flt(d - 1)
      b, y = chance(0.3) ? int(d - 1) : flt(d - 1)
      (a, x), (b, y) = [b, y], [a, x] if chance(0.3)
      ["(#{a} #{op} #{b})", "T.fop(:#{op}, #{x}, #{y}, #{l})"]
    when 7
      a, x = int(d - 1)
      ["#{a}.to_f", "T.f(#{x})"]
    when 8
      a, x = flt(d - 1)
      a = "(#{a})" if a =~ /\A\d/
      ["(-#{a})", "(-#{x})"]
    when 9
      a, x = flt(d - 1)
      ["#{a}.abs", "#{x}.abs"]
    when 10
      a, x = chance(0.5) ? int(d - 1) : flt(d - 1)
      ["Math.sqrt(#{a})", "T.sqrt(#{x}, #{l})"]
    else
      (c, z), (a, x), (b, y) = cond(d - 1), flt(d - 1), flt(d - 1)
      ["(#{c} ? #{a} : #{b})", "(#{z} ? #{x} : #{y})"]
    end
  end

  def cond(d)
    case @r.rand(d <= 0 ? 7 : 12)
    when 0..3
      op = pick(CMP)
      (a, x), (b, y) = int(d - 1), int(d - 1)
      ["(#{a} #{op} #{b})", "(#{x} #{op} #{y})"]
    when 4
      return %w[@b @b] unless @float_ok
      op = pick(CMP)
      a, x = flt(d - 1)
      b, y = chance(0.4) ? int(d - 1) : flt(d - 1)
      ["(#{a} #{op} #{b})", "(#{x} #{op} T.f(#{y}))"]
    when 5
      i = @r.rand(-4..3)
      l = line
      chance(0.5) ? %w[@b @b] : ["@t[#{i}]", "T.rd(:bool, @t, #{i}, #{l})"]
    when 6 then [v = pick(vars(:bool) + ["@b"]), v]
    when 7, 8
      op = pick(%w[&& ||])
      (a, x), (b, y) = cond(d - 1), cond(d - 1)
      ["(#{a} #{op} #{b})", "(#{x} #{op} #{y})"]
    when 9
      a, x = cond(d - 1)
      ["(!#{a})", "(!#{x})"]
    else
      (a, x), (b, y) = cond(d - 1), cond(d - 1)
      op = pick(%w[== !=])
      ["(#{a} #{op} #{b})", "(#{x} #{op} #{y})"]
    end
  end

  def vars(kind)
    @types.select { |_, t| kind == :int ? %i[i32 u32 i64].include?(t) : t == kind }.keys
  end

  # ---- statements
  def assign(ind)
    l = line
    all = @types.keys.grep_v(/^[kz]/) + %w[@i @u @w @b]
    all << "@f" if @float_ok
    all.reject! { |v| @types[v] == :f32 } unless @float_ok
    v = pick(all)
    t = @types[v] || IVARS[v]
    if t == :bool
      a, x = cond(2)
      return out("#{ind}#{v} = #{a}", "#{ind}#{v} = #{x}")
    end
    a, x = t == :f32 && chance(0.8) ? flt(2) : int(3)
    if chance(0.35)
      op = pick(t == :f32 ? %w[+ - * /] : %w[+ - * & | ^ >> %])
      f = t == :f32 ? "fop" : "op"
      out("#{ind}#{v} #{op}= #{a}", "#{ind}#{v} = T.fit(:#{t}, T.#{f}(:#{op}, #{v}, #{x}, #{l}), #{l})")
    else
      # half of the wide values are masked, so that they often fit
      a, x = "#{a} & 0xffff", "#{x} & 0xffff" if t != :f32 && chance(0.4)
      out("#{ind}#{v} = #{a}", "#{ind}#{v} = T.fit(:#{t}, #{x}, #{l})")
    end
  end

  def store(ind)
    l = line
    i, y = index(2)
    if chance(0.2)
      a, x = int(2)
      return out("#{ind}@s.setbyte(#{i}, #{a})", "#{ind}T.wr(:i32, @s, #{y}, #{x}, #{l})")
    end
    v = pick(@float_ok ? %w[@a @l @g @t] : %w[@a @l @t])
    t = ARRAYS[v]
    if t == :bool
      a, x = cond(1)
      return out("#{ind}@t[#{i}] = #{a}", "#{ind}T.wr(:bool, @t, #{y}, #{x}, #{l})")
    end
    a, x = t == :f32 && chance(0.7) ? flt(2) : int(2)
    if chance(0.4)
      op = pick(%w[+ - *])
      f = t == :f32 ? "fop" : "op"
      n = l
      out("#{ind}#{v}[#{i}] #{op}= #{a}",
          "#{ind}i#{n} = #{y}; o#{n} = T.rd(:#{t}, #{v}, i#{n}, #{l}); T.wr(:#{t}, #{v}, i#{n}, T.#{f}(:#{op}, o#{n}, #{x}, #{l}), #{l})")
    else
      out("#{ind}#{v}[#{i}] = #{a}", "#{ind}T.wr(:#{t}, #{v}, #{y}, #{x}, #{l})")
    end
  end

  # What stands in the loops of a "kernel": little that fails but the indices
  def kernel_line(ind)
    l = line
    e = lambda do |t = pick(%w[@a @a @l])|
      i, y = counted
      ["#{t}[#{i}]", "T.rd(:#{ARRAYS[t]}, #{t}, #{y}, #{l})"]
    end
    two = lambda { |f| a, b = e.("@a"), e.("@a"); [f % [a[0], b[0]], f % [a[1], b[1]]] }
    k, m = @count
    x, y = case @r.rand(9)
           when 0, 1 then e.call
           when 2 then two.("(%s + %s) >> #{pick([1, 1, 2, 7])}")
           when 3 then two.("(%s - %s) >> #{pick([1, 1, 3, 32])}")
           when 4 then two.("(%s * #{k} - %s * #{m}) >> #{pick([0, 1, 15])}")
           when 5
             a, b, c, d = Array.new(4) { e.("@a") }
             n = pick([0, 1, 15, 30])
             ["(#{a[0]} * #{b[0]} + #{c[0]} * #{d[0]}) >> #{n}",
              "T.op(:>>, T.op(:+, T.op(:*, #{a[1]}, #{b[1]}, #{l}), T.op(:*, #{c[1]}, #{d[1]}, #{l}), #{l}), #{n}, #{l})"]
           when 6 then ["#{k} * 3 + #{m}"] * 2
           when 7 then two.("(%s * 31 + %s) & 0xffffff")
           else ["v1 & 63"] * 2
           end
    case @r.rand(5)
    when 0, 1 then out("#{ind}v1 = #{x}", "#{ind}v1 = T.fit(:i32, #{y}, #{l})")
    when 2 then out("#{ind}w1 += #{x}", "#{ind}w1 = T.op(:+, w1, #{y}, #{l})")
    else
      t = pick(%w[@a @a @l])
      i, j = counted
      out("#{ind}#{t}[#{i}] = #{x}", "#{ind}T.wr(:#{ARRAYS[t]}, #{t}, #{j}, #{y}, #{l})")
    end
  end

  # A loop as people write them: a counter, a second one beside it, and arrays
  # read and written by both. It may run past their ends and past int32.
  def count_loop(ind, depth)
    k, m, z = "k#{@loops += 1}", "k#{@loops += 1}", "z1"
    outer = @count
    far = chance(0.05)
    up = far || chance(0.75)
    s = pick([1, 1, 1, 2, 3])
    from = far ? 2147483644 : up ? pick([0, 0, 0, 1, 2, -1, -4]) : pick([3, 3, 3, 2, 4])
    to = far ? 2147483647 : up ? pick(["4", "4", "3", "5", "@a.size", "@l.length", "(p & 3)"]) : pick(["0", "0", "-1", "(p & 1)"])
    out("#{ind}#{k} = #{from}")
    out("#{ind}#{m} = #{pick(["0", "0", "1", "3", "-1", "(p & 3)"])}")
    out("#{ind}#{z} = #{pick(["1", "0", "2", "(p & 3) - 1"])}") if outer.nil?
    @types[k] = @types[m] = :i32
    @types[z] = :i32
    c = pick(up ? ["#{k} < #{to}", "#{k} < #{to}", "#{k} <= #{to}", "#{to} > #{k}", "#{k} + 1 < #{to}"] : ["#{k} > #{to}", "#{k} >= #{to}", "#{to} < #{k}"])
    c = "#{k} <= #{to}" if far
    w = chance(0.6)
    w ? out("#{ind}while #{c}") : out("#{ind}until !(#{c})")
    @count = [k, m]
    step = lambda do
      l = line
      out("#{ind}  #{k} #{up ? "+" : "-"}= #{s}", "#{ind}  #{k} = T.fit(:i32, #{k} #{up ? "+" : "-"} #{s}, #{l})")
    end
    second = lambda do
      l = line
      e = pick(["#{m} + 1", "#{m} + 1", "#{m} + 2", "#{m} - 1", "#{m} + z1", "#{m} - z1", "(#{m} + 1) % 4", "(#{m} + 3) & 3"])
      x, y = chance(0.4) ? cond(1).map { |v| " if #{v}" } : ["", ""]
      out("#{ind}  #{m} = #{e}#{x}", "#{ind}  #{m} = T.fit(:i32, #{e}, #{l})#{y}")
    end
    first = chance(0.3)
    early = chance(0.3)
    step.call if first
    second.call if early
    if @kernel
      (1 + @r.rand(3)).times { kernel_line("#{ind}  ") }
      keep = @types.dup                          # what the inner loop assigns can be nil after it
      count_loop("#{ind}  ", depth - 1) if depth > 0 && chance(0.6)
      @types = keep
      kernel_line("#{ind}  ") if chance(0.3)
      @count = [k, m]
    else
      chance(0.5) ? 1.upto(1 + @r.rand(3)) { store("#{ind}  ") } : body(1 + @r.rand(3), "#{ind}  ", depth - 1, first && !early)
    end
    second.call unless early
    out("#{ind}  break if #{(x = cond(1))[0]}", "#{ind}  break if #{x[1]}") if !@kernel && chance(0.2)
    step.call unless first
    out("#{ind}end")
    @count = outer
  end

  def body(n, ind, depth, in_loop)
    before = @types.keys
    n.times do
      case @r.rand(14)
      when 0..5 then assign(ind)
      when 6..8 then store(ind)
      when 9, 10
        next assign(ind) if depth <= 0
        c, z = cond(2)
        w = chance(0.8)
        out("#{ind}#{w ? "if" : "unless"} #{c}", "#{ind}#{w ? "if" : "unless"} #{z}")
        body(1 + @r.rand(2), "#{ind}  ", depth - 1, in_loop)
        if chance(0.5)
          out("#{ind}else")
          body(1 + @r.rand(2), "#{ind}  ", depth - 1, in_loop)
        end
        out("#{ind}end")
      when 11
        next assign(ind) if depth <= 0
        next count_loop(ind, depth) if @types.key?("p") && chance(0.6)
        k = "k#{@loops += 1}"
        out("#{ind}#{k} = 0")
        @types[k] = :i32
        n2 = @r.rand(1..5)
        chance(0.7) ? out("#{ind}while #{k} < #{n2}") : out("#{ind}until #{k} >= #{n2}")
        out("#{ind}  #{k} += 1")
        body(1 + @r.rand(3), "#{ind}  ", depth - 1, true)
        out("#{ind}end")
      when 12
        next assign(ind) unless in_loop
        c, z = cond(1)
        w = pick(%w[break next])
        out("#{ind}#{w} if #{c}", "#{ind}#{w} if #{z}")
      else
        next assign(ind) if chance(0.6)
        c, z = cond(1)
        r, x = result
        out("#{ind}return#{r} if #{c}", "#{ind}return#{x} if #{z}")
      end
    end
    # a counter made in a branch can be nil after it
    @types.select! { |v, _| before.include?(v) } unless ind == "    "
  end

  def result
    l = line
    case @ret
    when :void then ["", ""]
    when :bool then cond(2).map { |s| " #{s}" }
    else
      a, x = @ret == :f32 && chance(0.8) ? flt(2) : int(2)
      [" #{a}", " T.fit(:#{@ret}, #{x}, #{l})"]
    end
  end

  def method(name, params, ret)
    @ret = ret
    @types = params.dup
    @loops = 0
    out("  # @native")
    out("  #: (#{params.values.map { |t| NAMES[t] }.join(", ")}) -> #{NAMES[ret] || "void"}")
    out("  def #{name}(#{params.keys.join(", ")})", "  def #{name}_(#{params.keys.join(", ")})")
    unless @in_helper
      { "v1" => :i32, "v2" => :i32, "u1" => :u32, "w1" => :i64, "f1" => :f32, "b1" => :bool }.each do |v, t|
        next if t == :f32 && !@float_ok
        n = t == :bool ? "false" : t == :f32 ? "1.5" : @r.rand(0..99).to_s
        out("    #{v} = #{n}#{" #: #{NAMES[t]}" if %i[u32 i64].include?(t)}")
        @types[v] = t
      end
    end
    if @kernel && !@in_helper
      (1 + @r.rand(2)).times { count_loop("    ", 1) }
    else
      body(@in_helper ? 2 : 3 + @r.rand(6), "    ", 2, false)
    end
    r, x = result
    out("   #{r}", "   #{x}")
    out("  end")
  end

  def one(cls)
    @kernel = chance(0.4)
    @float_ok = !@kernel && chance(0.5)
    @helper = nil
    out("class #{cls}")
    out("  K = #{@r.rand(-9..99)}")
    IVARS.each { |v, t| out("  # @rbs #{v}: #{NAMES[t]}") }
    ARRAYS.each { |v, t| out("  # @rbs #{v}: Array[#{NAMES[t]}]") }
    out("  # @rbs @s: String")
    if chance(0.3)
      @in_helper = true
      floats = @float_ok
      @float_ok = false
      method("h", { "x" => :i32, "y" => :i64 }, :i32)
      @float_ok = floats
      @in_helper = false
      @helper = "h"
      @model[-1] = "  end\n  def h_c(x, y, l)\n    x = T.fit(:i32, x, l)\n    y = T.fit(:i64, y, l)\n    h_(x, y)\n  end"
    end
    params = { "p" => :i32, "q" => pick(%i[i32 u32 i64]) }
    params["r"] = :f32 if @float_ok
    ret = pick(@float_ok ? %i[i32 u32 i64 f32 bool void] : %i[i32 u32 i64 bool void])
    method("m", params, ret)
    out("end")
    keep = IVARS.keys
    @model[-1] = <<~R.chomp
      def m(#{params.keys.join(", ")})
        o = [#{keep.join(", ")}]
        begin
          @f = T.f(@f)
          r = m_(#{params.map { |k, t| t == :f32 ? "T.f(#{k})" : k }.join(", ")})
          @f = o[3] if T.same(o[3], @f)
          r
        rescue PaotError
          #{keep.each_with_index.map { |k, i| "#{k} = o[#{i}]" }.join("; ")}
          raise
        end
      end
      end
    R
    @methods << Method.new(cls: cls, floats: @float_ok, params: params, void: ret == :void, small: @kernel)
  end

  # ---- inputs
  def value(t)
    case t
    when :bool then chance(0.5)
    when :f32 then chance(0.25) ? pick(INTS) : chance(0.5) ? pick(chance(0.2) ? SPECIAL : FLOATS) : @r.rand * 1000 - 500
    else
      return @r.rand(0..50) if chance(0.65)
      lo, hi = { i32: [-2**31, 2**31 - 1], u32: [0, 2**32 - 1], i64: [-2**63, 2**63 - 1] }[t]
      v = chance(0.7) ? pick(INTS) : @r.rand(lo..hi)
      v.between?(lo, hi) ? v : lo
    end
  end

  def cases
    @methods.flat_map do |m|
      Array.new(4) do |i|
        iv = IVARS.to_h { |v, t| [v, value(t)] }
        ARRAYS.each { |v, t| iv[v] = Array.new(chance(0.85) ? 4 : 3 + @r.rand(6)) { m.small && t != :bool && t != :f32 && chance(0.97) ? @r.rand(-50..200) : value(t) } }
        # sometimes one element is not of the type: it matters when it is read
        chance(0.12) and (a = iv[pick(%w[@a @a @l @g])])[@r.rand(a.size)] = pick([nil, 1.5, 2**31, -2**40, true])
        iv["@s"] = Array.new(4) { @r.rand(256) }.pack("C*")
        Harness::Case.new(id: "#{m.cls}_#{i}", cls: m.cls, meth: "m", args: m.params.values.map { |t| value(t) }, iv: iv, void: m.void)
      end
    end
  end
end

FUZZ_LOCK = Mutex.new        # check and its counts are not for several threads

def fuzz_batch(seed, n, base, san)
  f = Fuzz.new(seed, n, base)
  name = "fuzz#{base}"
  native = f.native.join("\n") + "\n"
  notes = Harness.compile(name, native)
  Harness.compile(name, native, opt: false)
  refused = notes.to_h { |t| [t[/ (F\d+)#/, 1], t] }
  cases = f.cases
  floats = f.methods.select(&:floats).map(&:cls)
  live = cases.reject { |c| refused[c.cls] }
  c = Harness.run_c(name, live, san)
  plain = Harness.run_c("#{name}.plain", live, ["-O0"])
  FUZZ_LOCK.synchronize { MACHINES.each { |m| m.compare(name, live, c) } }
  # The method itself runs only where C ended well: elsewhere it may shift by
  # 2**40 or write a[2**40], which takes CRuby all the memory there is
  well = live.select { |k| c[k.id].start_with?("ok") && !floats.include?(k.cls) }
  jobs = Harness.engines.flat_map do |en|
    [[:"model_#{en}", -> { Harness.run_ruby("#{name}m", f.model.join("\n") + "\n", live, en) }],
     [:"plain_#{en}", -> { Harness.run_ruby(name, native, well, en) }]]
  end
  [native, refused, live, { c: c, model_no_opt: plain }.merge(jobs.map { |k, j| Thread.new { [k, j.call] } }.to_h(&:value))]
end

def fuzz
  total = (ENV["PAOT_FUZZ"] || 1600).to_i
  seed = (ENV["PAOT_SEED"] || 1).to_i
  size = 200
  queue = (0...(total.to_f / size).ceil).to_a
  results = Array.new(4) do
    Thread.new do
      list = []
      while (b = queue.shift)
        # one batch in four optimized and 32-bit, the rest under the sanitizers
        fast = Harness.m32? ? %w[-O2 -m32 -msse2 -mfpmath=sse -fexcess-precision=standard] : %w[-O2]
        list << fuzz_batch(seed * 1000 + b, size, b * size, b % 4 == 3 ? fast : ["-O0", *Harness::SAN])
      end
      list
    end
  end.flat_map(&:value)
  tally = Hash.new(0)
  shown = 0
  results.each do |native, refused, live, r|
    refused.each_value do |t|
      tally[:refused] += 1
      check(t =~ /does not fit|calls h, which was refused/, "fuzz: refused for another reason", t)
    end
    live.each do |c|
      got = r[:c][c.id].to_s
      tally[got[/\A(ok|err \S+)/]] += 1
      cut = ->(s) { s.to_s.sub(/\A(err \S+ \d+ -?\d+)[^|]*/, '\1 ') }
      bad = r.select do |k, o|
        case k
        when /model/ then cut[got] != cut[o[c.id]]
        when /plain/ then got.start_with?("ok") && o.key?(c.id) && o[c.id] != got
        end
      end
      next if bad.empty?
      $failed += 1
      next if (shown += 1) > 3
      puts "FAIL fuzz #{c.id} m(#{c.args.join(", ")}) #{c.iv}"
      puts "  C: #{got}", bad.map { |k, o| "  #{k}: #{o[c.id]}" }
      from = native.lines.index("class #{c.cls}\n")
      puts native.lines[from..].take_while { |l| l != "end\n" }.each_with_index.map { |l, i| "  #{from + i + 1}: #{l}" }.join
    end
  end
  puts "fuzz: #{results.size * size} methods, #{tally.values.sum - tally[:refused]} calls: #{tally.sort_by { |_, v| -v }.map { |k, v| "#{k} #{v}" }.join(", ")}"
end
