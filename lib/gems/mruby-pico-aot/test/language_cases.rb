# language.md, line by line. Each entry is one method in a class of its own.
#
#   same  the same outcome in C, CRuby and mruby (result, ivars, arrays)
#   gives C gives this result where Ruby gives another (chapter 5), or the
#         result as the driver prints it
#   err   C ends in this exception: class, line of the body, value
#   no    refused, with this reason
#
# sig is the "#:" line, params the parameters; `pre` goes into the class
# before the method, `iv` are the instance variables' values.
class LanguageCases
  Entry = Struct.new(:id, :kind, :title, :source, :args, :iv, :expect, :void, :freeze, :stop, :first, keyword_init: true)
  attr_reader :list

  def initialize
    @list = []
    @line = 1
    define
  end

  def source = @list.map(&:source).join

  def add(kind, title, sig, params, args, body, pre: "", iv: {}, freeze: [], stop: nil, expect: nil, mark: "  # @native\n  #: #{sig}\n")
    id = @list.size
    head = "class C#{id}\n#{pre}#{mark}  def m(#{params})\n"
    source = "#{head}#{body}  end\nend\n"
    @list << Entry.new(id: id, kind: kind, title: title, source: source, args: args, iv: iv, expect: expect,
                       void: sig.end_with?("void"), freeze: freeze, stop: stop, first: @line + head.lines.size)
    @line += source.lines.size
  end

  def same(title, sig, params, args, body, **o) = add(:same, title, sig, params, args, body, **o)
  def gives(title, want, sig, params, args, body, **o) = add(:gives, title, sig, params, args, body, expect: want, **o)
  def err(title, want, sig, params, args, body, **o) = add(:err, title, sig, params, args, body, expect: want, **o)
  def no(title, want, sig, params, body, **o) = add(:no, title, sig, params, [], body, expect: want, **o)

  def define
    big = 2**31
    # ---- 1. marks and types
    same "the example of chapter 1", "(int32) -> void", "n", [3], <<~R, iv: { "@x" => [1, 2, 3], "@vx" => [10, 20, 30], "@count" => 5 }, pre: <<~P
      i = 0
      while i < n
        @x[i] += @vx[i]
        i += 1
      end
      @count += 1
    R
      # @rbs @x: Array[int32]
      # @rbs @vx: Array[int32]
      # @rbs @count: int32
    P
    no "@native without a type line", "no type: write", "", "x", "x\n", mark: "  # @native\n"
    no "@native with an old-style type below", "no type: write", "", "", "1\n", mark: "  # @native\n  # -> Integer\n".sub("  # -> Integer\n", "")
    same "Integer is int32", "(Integer) -> Integer", "x", [7], "x + 1\n"
    err "Integer is 32 bits", ["RangeError", 1, big], "(Integer) -> Integer", "x", [big - 1], "x + 1\n"
    no "Float in the signature", "write float32, not Float", "(Float) -> float32", "x", "x\n"
    no "Float for an ivar", "@a is declared Float", "() -> float32", "", "@a\n", pre: "  # @rbs @a: Float\n"
    no "Float on a line", "write float32, not Float", "() -> float32", "", "x = 1.0 #: Float\nx\n"
    no "a type that is not one", "the type Hash is not supported", "(Hash) -> int32", "x", "1\n"
    no "too few types", "fewer parameters", "(int32) -> int32", "x, y", "1\n"
    no "too many types", "more parameters", "(int32, int32) -> int32", "x", "1\n"
    no "a type line in another form", "must look like", "int32 -> int32", "x", "1\n"
    same "uint32 holds 4294967295", "(uint32) -> uint32", "x", [2**32 - 1], "y = x #: uint32\ny\n"
    err "uint32 has no -1", ["RangeError", 1, -1], "(int32) -> void", "x", [1], "y = x - 2 #: uint32\n"
    same "int64 holds 64 bits", "(int64) -> int64", "x", [2**63 - 1], "y = x - 1 #: int64\ny + 1\n"
    same "bool", "(bool, bool) -> bool", "a, b", [true, false], "c = a && !b\nc == true\n"
    same "bool ivars", "() -> bool", "", [], "@b = !@b\n@b\n", pre: "  # @rbs @b: bool\n", iv: { "@b" => true }
    no "an integer as a condition", "an integer is used as a condition", "(int32) -> int32", "x", "if x\n1\nelse\n2\nend\n"
    no "an integer in &&", "an integer is used as a condition", "(int32) -> bool", "x", "x && true\n"
    no "a float as a condition", "a float is used as a condition", "(float32) -> int32", "x", "return 1 if x\n2\n"
    [0, 15, 31, 32, 40, 47].each do |n|
      same "a shift whose high bits are not read, by #{n}", "(int32, uint32) -> int32", "x, n", [0x7ffff0ff, n], "((x & 255) << (n & 47)) & 0xffff\n"
    end
    same "void gives nil", "(int32) -> void", "x", [1], "x + 1\n"
    same "Array[bool]", "(Array[bool], int32) -> bool", "a, x", [[true, false, true], 5], "a[1] = !a[0] || x > 4\na[2] = a[1] && x > 7\na[0] = a[-1] == a[2]\nb = a[1]\nb && a[0]\n"
    # ---- loops: the checks that are taken out must be the ones that hold
    turns = "t = 0\nwhile t < 9\n  i = 0\n  while i < a.size\n%s    i += 1\n  end\n  t += 1\nend\ns\n"
    err "a Float that appears late in a nest", ["TypeError", 6, 3], "(Array[int32]) -> int32", "a", [[1, 2, 3, 4.0]],
        "s = 0\n" + turns % "    s = (s + a[i]) & 255\n"
    err "an element too wide in a nest, after others", ["RangeError", 6, big], "(Array[int32]) -> int32", "a", [[1, 2, 3, big]],
        "s = 0\n" + turns % "    s = (s + a[i]) & 255\n"
    same "a nest that never reads the wrong element", "(Array[int32]) -> int32", "a", [[1, 2, 3, nil]],
         "s = 0\n" + (turns % "    s = (s + a[i]) & 255\n").sub("a.size", "3")
    err "a wrong element first read when the array was looked at", ["TypeError", 7, 3], "(Array[int32]) -> int32", "a", [[1, 2, 3, nil]],
        "s = 0\n" + (turns % "    s = (s + a[i]) & 255\n").sub("  i = 0\n", "  i = 0\n  n = t < 7 ? 3 : 4\n").sub("a.size", "n")
    same "a counter times a negative number as the index", "(Array[int32], int32) -> int32", "a, d", [[1, 20, 300, 4000], -1],
         "i = 0\ns = 0\nwhile i < 4\n  s = s * 3 + a[i * d]\n  i += 1\nend\ns\n"
    err "a value that is only small after the first turn", ["IndexError", 4, 200], "(Array[int32], int32) -> int32", "a, k", [[1, 2, 3, 4], 200],
        "i = 0\ns = 0\nwhile i < 9\n  s += a[k]\n  k = (k + 1) % 4\n  i += 1\nend\ns\n"
    # one array under two types: a[1] is written through b when t is 7
    twice = [1, 2, 3, 4]
    err "one array as int32 and int64 in a nest", ["RangeError", 6, 2**40], "(Array[int32], Array[int64]) -> int32", "a, b", [twice, twice],
        "s = 0\n" + turns % "    s = (s + a[i]) & 255\n    b[1] = 1 << 40 if t == 7\n"
    err "a counter that passes int32", ["RangeError", 5, big], "(Array[int32]) -> int32", "a", [[1]],
        "i = 2147483646\ns = 0\nwhile i <= 2147483647\n  s += a[0]\n  i += 1\nend\ns\n"
    err "the index passes the end in the last turn", ["IndexError", 4, 3, nil, "| [i9,i9,i9]"], "(Array[int32]) -> void", "a", [[1, 2, 3]],
        "i = 0\nn = a.size\nwhile i <= n\n  a[i] = 9\n  i += 1\nend\n"
    err "a step of the wrong sign", ["IndexError", 5, -4], "(Array[int32], int32) -> int32", "a, d", [[1, 2, 3], -1],
        "i = 0\ns = 0\nk = 0\nwhile i < 9\n  s += a[k]\n  k += d\n  i += 1\nend\ns\n"
    err "a sum of two products past 64 bits", ["RangeError", 1, 0, "the result needs more than 64 bits"],
        "(int32, int32) -> int32", "a, b", [-big, -big], "(a * a + b * b) >> 15\n"
    err "a sum of int64 past 64 bits, shifted", ["RangeError", 1, 0, "the result needs more than 64 bits"],
        "(int64, int64) -> int32", "a, b", [2**63 - 1, 2**63 - 1], "((a - 1) + (b - 1)) >> 15\n"
    err "a sum of two products that does not fit", ["RangeError", 1, 2**47, "does not fit int32"],
        "(int32, int32) -> int32", "a, b", [-big, 1], "(a * a + b * b) >> 15\n"
    same "halves of sums and differences", "(int32, int32) -> int64", "a, b", [-big, big - 1],
         "x = (a + b) >> 1\ny = (a - b) >> 1\nz = (b - a) >> 1\nv = (a + a) >> 1\nw = (b + b) >> 5\nu = (a - 1) >> 32\nx + y * 3 + z * 5 + v * 7 + w * 11 + u * 13\n"
    err "nil in an Array[bool]", ["TypeError", 1, 1, "a[1] is not true or false"], "(Array[bool]) -> bool", "a", [[true, nil]], "a[1]\n"
    err "an Integer in an Array[bool]", ["TypeError", 1, 0], "(Array[bool]) -> bool", "a", [[1]], "a[0]\n"
    err "outside an Array[bool]", ["IndexError", 1, 1], "(Array[bool]) -> void", "a", [[true]], "a[1] = false\n"
    no "an integer put into an Array[bool]", "is bool, not an integer", "(Array[bool]) -> void", "a", "a[0] = 1\n"
    no "+ on an Array[bool]", "a bool + an integer", "(Array[bool]) -> void", "a", "a[0] += 1\n"
    same "Array[int64]", "(Array[int64]) -> int64", "a", [[2**40, 1]], "a[1] = a[0] * 2\na[1]\n"
    same "Array[float32], exact values", "(Array[float32]) -> float32", "a", [[0.5, 1.25]], "a[0] = a[1] * 2.0\na[0]\n"
    same "String bytes", "(String) -> int32", "s", ["ab\xff".b], "s.setbyte(0, s.getbyte(2))\ns.setbyte(-1, 300)\ns.bytesize + s.getbyte(-2)\n"
    gives "elements are doubles, read as single", "f13421773p-27", "(Array[float32]) -> float32", "a", [[0.1]], "a[0]\n"
    same "a local's type comes from its first assignment", "(int32) -> int32", "n", [3], "x = 1.5\nx = x * n\ny = 2\ny += x.to_i\ny\n"
    same "a type given at a later assignment", "(int32) -> uint32", "n", [3], "h = 2166136261\nh = (h * 16777619 ^ n) & 0xffffffff #: uint32\nh\n"
    no "two types for one variable", "is declared", "() -> int64", "", "x = 1 #: int64\nx = 2 #: uint32\nx\n"
    no "a type for nothing", "goes at the end of a line that assigns", "(Array[int32]) -> void", "a", "a[0] = 1 #: int64\n"
    no "one type for two variables", "one assignment per line", "() -> int32", "", "x = 1; y = 2 #: int64\nx\n"
    no "a parameter's type cannot be changed", "x is declared int32 and int64", "(int32) -> void", "x", "x = 2 #: int64\n"

    # ---- integers and floats
    gives "an Integer argument for float32", "f1p-1", "(float32) -> float32", "x", [1], "x / 2\n"
    same "x / 2.0 is the same everywhere", "(float32) -> float32", "x", [1], "x / 2.0\n"
    gives "an Integer in a float32 ivar", "f1p-1", "() -> float32", "", [], "@v / 2\n", pre: "  # @rbs @v: float32\n", iv: { "@v" => 1 }
    same "an unchanged ivar keeps its Integer", "(bool) -> void", "c", [false], "@v = 1.5 if c\n", pre: "  # @rbs @v: float32\n", iv: { "@v" => 1 }
    same "an unchanged ivar keeps its double", "(bool) -> void", "c", [false], "@v = 1.5 if c\n", pre: "  # @rbs @v: float32\n", iv: { "@v" => 0.1 }
    same "a changed float32 ivar", "() -> void", "", [], "@v += 1.5\n", pre: "  # @rbs @v: float32\n", iv: { "@v" => 1 }
    same "a mixed array", "(Array[float32]) -> float32", "a", [[0, 0.5, 1]], "a[0] + a[1] + a[2]\n"
    gives "arrays are written with Floats", "N | | [f1p1,f1p-1]", "(Array[float32]) -> void", "a", [[0, 0.5]], "a[0] = 2\n"
    gives "an integer for a float32 local", "f1p-1", "() -> float32", "", [], "x = 0.0\nx = 1\nx / 2\n"
    gives "a local declared float32", "f3p-1", "(int32) -> float32", "n", [3], "x = n #: float32\nx / 2\n"
    gives "an integer returned as float32", "f3p0", "(int32) -> float32", "n", [3], "n\n"
    gives "an integer given to a float32 parameter of a method", "f3p-1", "(int32) -> float32", "n", [3], "half(n)\n", pre: "  # @native\n  #: (float32) -> float32\n  def half(x)\n    x / 2\n  end\n"
    gives "above 2**24 an integer is rounded", "f1p24", "(float32) -> float32", "x", [2**24 + 1], "x\n"
    gives "an element above 2**24 too", "f1p24", "(Array[float32]) -> float32", "a", [[2**24 + 1]], "a[0]\n"
    err "a Float argument for int32", ["TypeError", 0, 0], "(int32) -> int32", "x", [1.0], "x\n"
    err "a Float argument for int64", ["TypeError", 0, 0], "(int64) -> int64", "x", [1.0], "x\n"
    err "a Float in an int32 ivar", ["TypeError", 0, 0], "() -> int32", "", [], "@v\n", pre: "  # @rbs @v: int32\n", iv: { "@v" => 1.0 }
    err "a Float in an Array[int32]", ["TypeError", 1, 1], "(Array[int32]) -> int32", "a", [[1, 2.0]], "a[0] + a[1]\n"
    err "a Float in an Array[int64]", ["TypeError", 1, 0], "(Array[int64]) -> int64", "a", [[1.5]], "a[0]\n"
    err "nil in an Array[float32]", ["TypeError", 1, 0], "(Array[float32]) -> float32", "a", [[nil]], "a[0]\n"
    no "a float for an int32 local", "write to_i", "(float32) -> int32", "x", "y = 1\ny = x\ny\n"
    no "a float for an int32 ivar", "write to_i", "(float32) -> void", "x", "@v = x\n", pre: "  # @rbs @v: int32\n"
    no "a float for an int32 element", "write to_i", "(Array[int32]) -> void", "a", "a[0] = 1.5\n"
    no "a float returned as int32", "write to_i", "(float32) -> int32", "x", "x\n"
    no "a float for an int32 parameter of a method", "write to_i", "(float32) -> int32", "x", "g(x)\n", pre: "  # @native\n  #: (int32) -> int32\n  def g(x)\n    x\n  end\n"
    no "a float for a local declared int64", "write to_i", "(float32) -> void", "x", "y = x #: int64\n"

    # ---- 2. widths
    same "64 bits inside an expression", "(int32, int32) -> int32", "a, b", [2_000_000_000, 30_000], "(a * b) >> 15\n"
    same "a * b + c * d", "(int32, int32, int32, int32) -> int32", "a, b, c, d", [100_000, 100_000, 90_000, 90_000], "(a * b + c * d) >> 8\n"
    same "a random number without a change", "(int32) -> int32", "s", [2_147_483_647], "s = (s * 1103515245 + 12345) & 0x7fffffff\ns\n"
    err "a local", ["RangeError", 2, 3_000_000_000, "C#m line L: 3000000000 does not fit int32 (sum). Declare it \"#: int64\", or mask it with & 0xffffffff"], "(int32) -> void", "x", [1_000_000_000], "sum = x\nsum = sum * 3\n"
    err "an op-assign tells the exact value", ["RangeError", 2, 3_000_000_000], "(int32) -> void", "x", [1_500_000_000], "sum = x\nsum += x\n"
    err "a parameter", ["RangeError", 1, big], "(int32) -> void", "x", [big - 1], "x += 1\n"
    err "an ivar", ["RangeError", 1, big, "C#m line L: 2147483648 does not fit int32 (@v). Declare it int64 in its \"# @rbs\" line, or mask it with & 0xffffffff"], "(int32) -> void", "x", [big - 1], "@v = x + 1\n", pre: "  # @rbs @v: int32\n", iv: { "@v" => 1 }
    err "an element", ["RangeError", 1, big], "(Array[int32], int32) -> void", "a, x", [[0], big - 1], "a[0] = x + 1\n"
    err "a result", ["RangeError", 1, big], "(int32) -> int32", "x", [big - 1], "x + 1\n"
    err "an argument from Ruby", ["RangeError", 0, big], "(int32) -> int32", "x", [big], "1\n"
    err "a uint32 argument from Ruby", ["RangeError", 0, -1], "(uint32) -> int32", "x", [-1], "1\n"
    err "an argument of a method", ["RangeError", 1, big], "(int32) -> int32", "x", [big - 1], "g(x + 1)\n", pre: "  # @native\n  #: (int32) -> int32\n  def g(x)\n    x\n  end\n"
    err "an element that is already too big", ["RangeError", 1, big], "(Array[int32]) -> int32", "a", [[big]], "a[0]\n"
    no "a literal that does not fit", "3000000000 does not fit int32 (x)", "() -> int32", "", "x = 3000000000\n1\n"
    err "above 64 bits: *", ["RangeError", 1, 0], "(int64) -> int64", "x", [2**62], "(x * 4) >> 3\n"
    err "above 64 bits: +", ["RangeError", 1, 0], "(int64) -> int64", "x", [2**63 - 1], "x + 1\n"
    err "above 64 bits: -", ["RangeError", 1, 0], "(int64) -> int64", "x", [-2**63], "x - 1\n"
    err "above 64 bits: -x", ["RangeError", 1, 0], "(int64) -> int64", "x", [-2**63], "-x\n"
    err "above 64 bits: abs", ["RangeError", 1, 0], "(int64) -> int64", "x", [-2**63], "x.abs\n"
    err "above 64 bits: /", ["RangeError", 1, 0], "(int64, int64) -> int64", "x, y", [-2**63, -1], "x / y\n"
    err "above 64 bits: <<", ["RangeError", 1, 0], "(int64, int32) -> int64", "x, y", [1, 63], "x << y\n"
    same "-1 << 63 is still 64 bits", "(int64, int32) -> int64", "x, y", [-1, 63], "x << y\n"
    [[-7, 2], [7, -2], [-7, -2], [7, 2], [-8, 2], [-2**31, -1], [0, -5], [-1, 2**31 - 1]].each do |a, b|
      same "#{a} / and % #{b}", "(int32, int32) -> int64", "a, b", [a, b], "a / b * 1000 + a % b\n"
      same "#{a} / and % #{b}, int64", "(int64, int64) -> int64", "a, b", [a, b], "a / b * 1000 + a % b\n"
      same "#{a} / and % the literal #{b}", "(int32) -> int64", "a", [a], "a / #{b} * 1000 + a % #{b}\n"
    end
    same "-2**63 % -1", "(int64, int64) -> int64", "a, b", [-2**63, -1], "a % b\n"
    [[-7, 1], [-7, 40], [7, 100], [-7, 100], [3, -2], [-3, -4], [0, 99], [5, 0]].each do |a, n|
      same "#{a} >> #{n}", "(int32, int32) -> int64", "a, n", [a, n], "a >> n\n"
      same "#{a} >> the literal #{n}", "(int32) -> int64", "a", [a], "a >> #{n}\n"
    end
    [[-7, 1], [-7, 40], [7, -1], [-7, -100], [0, 99], [5, 0]].each do |a, n|
      same "#{a} << #{n}", "(int32, int32) -> int64", "a, n", [a, n], "a << n\n"
      same "#{a} << the literal #{n}", "(int32) -> int64", "a", [a], "a << #{n}\n"
    end
    same "FNV in uint32", "(String) -> uint32", "s", ["family"], "h = 2166136261 #: uint32\ni = 0\nwhile i < s.bytesize\n  h ^= s.getbyte(i)\n  h = (h * 16777619) & 0xffffffff\n  i += 1\nend\nh\n"
    same "xorshift in uint32", "(uint32) -> uint32", "x", [4_123_456_789], "x ^= (x << 13) & 0xffffffff\nx ^= x >> 17\nx ^= (x << 5) & 0xffffffff\nx\n"
    same "a sum in int64", "(int32) -> int64", "n", [100], "sum = 0 #: int64\ni = 0\nwhile i < n\n  sum += 2000000000\n  i += 1\nend\nsum\n"
    same "wrapping like C", "(int64) -> int32", "v", [3_000_000_000], "((v + 0x80000000) & 0xffffffff) - 0x80000000\n"
    same "the mask in the advice", "(int32) -> uint32", "x", [-1], "y = x & 0xffffffff #: uint32\ny\n"

    # ---- 3. instance variables
    ivs = "  # @rbs @a: int32\n  # @rbs @u: uint32\n  # @rbs @w: int64\n  # @rbs @f: float32\n  # @rbs @b: bool\n"
    same "every kind of number", "() -> void", "", [], "@a = -@a\n@u ^= 0xffffffff\n@w <<= 20\n@f *= 0.5\n@b = !@b\n", pre: ivs, iv: { "@a" => 5, "@u" => 1, "@w" => 2**40, "@f" => 1.5, "@b" => false }
    same "contents of an array and a String", "() -> void", "", [], "@d[1] = @s.getbyte(0)\n@s.setbyte(1, 66)\n", pre: "  # @rbs @d: Array[int32]\n  # @rbs @s: String\n", iv: { "@d" => [1, 2], "@s" => "AA" }
    no "an array ivar replaced", "only its contents can be changed", "() -> void", "", "@d = @e\n", pre: "  # @rbs @d: Array[int32]\n  # @rbs @e: Array[int32]\n"
    no "an ivar without a type", "@q has no type", "() -> int32", "", "@q\n"
    no "an ivar of a type that is not supported", "the type Hash is not supported", "() -> int32", "", "@q\n", pre: "  # @rbs @q: Hash\n"
    same "other ivars may have any type", "() -> int32", "", [], "@a\n", pre: "  # @rbs @q: Hash\n  # @rbs @a: int32\n", iv: { "@a" => 5 }
    callee = "  # @rbs @a: int32\n  # @native\n  #: (int32) -> int32\n  def g(x)\n    @a += x\n    @a\n  end\n"
    same "a method sees the change, and the caller its change", "() -> int32", "", [], "@a = 10\nx = g(5)\n@a = @a * 2\nx + @a + g(1)\n", pre: callee, iv: { "@a" => 1 }
    same "the value read before the call stays", "() -> int32", "", [], "@a + g(5) * 100\n", pre: callee, iv: { "@a" => 1 }
    err "an error in the callee leaves the ivars", ["ZeroDivisionError", -5, 0], "() -> int32", "", [], "@a = 10\ng(5)\n", pre: "  # @rbs @a: int32\n  # @native\n  #: (int32) -> int32\n  def g(x)\n    @a += x\n    x / (x - 5)\n  end\n", iv: { "@a" => 1 }
    err "after an error: numbers as before, arrays as far as it got", ["ZeroDivisionError", 4, 0, nil, "i1 | [i7,i0]"], "(Array[int32], int32) -> int32", "d, z", [[0, 0], 0], "@a = 2\nd[0] = 7\n@a = 3\nd[1] = 1 / z\n1\n", pre: "  # @rbs @a: int32\n", iv: { "@a" => 1 }
    err "nil in an int32 ivar", ["TypeError", 0, 0], "() -> int32", "", [], "@a\n", pre: ivs, iv: { "@a" => nil }
    err "nil in a bool ivar", ["TypeError", 0, 0], "() -> bool", "", [], "@b\n", pre: ivs, iv: { "@b" => nil }
    err "nil in an array ivar", ["TypeError", 0, 0], "() -> int32", "", [], "@d[0]\n", pre: "  # @rbs @d: Array[int32]\n", iv: { "@d" => nil }
    err "an ivar that is too big", ["RangeError", 0, 2**31], "() -> int32", "", [], "@a\n", pre: ivs, iv: { "@a" => 2**31 }
    err "the check is before any write", ["TypeError", 0, 0, nil, "N | [i0]"], "(Array[int32]) -> int32", "d", [[0]], "d[0] = 1\n@a\n", pre: ivs, iv: { "@a" => nil }
    err "a frozen object", ["FrozenError", 0, 0], "() -> void", "", [], "@a = 1\n", pre: ivs, iv: { "@a" => 0 }, freeze: ["self"]
    gives "a frozen object is only read", "i5", "() -> int32", "", [], "@a\n", pre: ivs, iv: { "@a" => 5 }, freeze: ["self"]
    err "a frozen array", ["FrozenError", 0, 0, nil, " | [i0]"], "(Array[int32]) -> void", "d", [[0]], "d[0] = 1\n", freeze: [0]
    gives "a frozen array is only read", "i5", "(Array[int32]) -> int32", "d", [[5]], "d[0]\n", freeze: [0]
    err "a frozen array written by a method", ["FrozenError", 0, 0], "(Array[int32]) -> void", "d", [[0]], "e = d\ng(e)\n", pre: "  # @native\n  #: (Array[int32]) -> void\n  def g(a)\n    a[0] = 1\n  end\n", freeze: [0]
    err "a frozen String", ["FrozenError", 0, 0], "(String) -> void", "s", ["a"], "s.setbyte(0, 1)\n", freeze: [0]

    # ---- 4. what can be written
    same "the integer operators", "(int32, int32) -> int64", "a, b", [-1234567, 89], "(a + b) * 3 - (a & b) + (a | b) ^ (a << 3) + ~b + -a + a.abs + (b >> 2)\n"
    same "the float operators", "(float32, float32) -> float32", "a, b", [-7.5, 2.0], "(a + b) * 3.0 - a / b + -a + a.abs + a % b\n"
    same "to_i goes to 0, to_f", "(float32) -> float32", "a", [-7.75], "a.to_i.to_f + 3.to_i.to_f + 1.5.to_f\n"
    same "Math.sqrt", "(int32) -> float32", "a", [144], "Math.sqrt(a) + Math.sqrt(2.25)\n"
    err "Math.sqrt of a negative number", ["Math::DomainError", 1, 0], "(float32) -> float32", "a", [-1.0], "Math.sqrt(a)\n"
    err "to_i of NaN", ["FloatDomainError", 1, 0], "(float32) -> int32", "a", [0.0], "(a / a).to_i\n"
    err "to_i above 32 bits", ["RangeError", 1, 3_000_000_000], "(float32) -> int32", "a", [3.0e9], "a.to_i\n"
    err "to_i above 64 bits", ["RangeError", 1, 0], "(float32) -> int64", "a", [1.0e20], "a.to_i\n"
    same "a float / 0 is not an error", "(float32) -> float32", "a", [-1.0], "a / 0\n"
    err "a float % 0 is", ["ZeroDivisionError", 1, 0], "(float32) -> float32", "a", [1.0], "a % 0\n"
    no "divmod", "divmod", "(int32) -> int32", "a", "a.divmod(3)\n1\n"
    no "**", "**", "(int32) -> int32", "a", "a ** 2\n"
    no "Math.sin", "Math.sin is not supported", "(float32) -> float32", "a", "Math.sin(a)\n"
    no "bits of a float", "needs integers: write to_i", "(float32) -> int32", "a", "a & 1\n"
    same "comparisons", "(int32, int32) -> int32", "a, b", [-1, 1], "r = 0\nr |= 1 if a == b\nr |= 2 if a != b\nr |= 4 if a < b\nr |= 8 if a <= b\nr |= 16 if a > b\nr |= 32 if a >= b\nr\n"
    same "comparisons over the sign and the width", "(int32, uint32, int64) -> int32", "a, b, c", [-1, 2**32 - 1, 2**32 - 1], "r = 0\nr |= 1 if a == b\nr |= 2 if b == c\nr |= 4 if a < b\nr |= 8 if c > a\nr |= 16 if b >= 0\nr\n"
    same "comparisons of floats and integers", "(float32, int32) -> int32", "a, b", [1.5, 1], "r = 0\nr |= 1 if a > b\nr |= 2 if b == 1.0\nr |= 4 if a / 0.0 * 0.0 == a\nr\n"
    same "&& || ! and or not", "(int32) -> bool", "a", [3], "(a > 1 && a < 5) || !(a == 3) and not a == 4\n"
    same "the right side only when needed", "(int32) -> bool", "a", [0], "a != 0 && 10 / a > 1 || a == 0 || 1 / a == 1\n"
    no "==  of a bool and an integer", "cannot be compared", "(bool) -> bool", "a", "a == 1\n"
    same "all op-assigns", "(int32) -> int64", "a", [100], "x = a #: int64\nx += 5\nx -= 1\nx *= 77\nx /= 3\nx %= 1000\nx <<= 4\nx >>= 1\nx |= 1\nx &= 0xfff\nx ^= 0xff\nx\n"
    same "a[i] += x", "(Array[int32], int32) -> void", "a, i", [[1, 2, 3], 1], "a[i] += 5\na[i + 1] *= a[i]\na[-3] -= 1\n"
    same "an assignment as a value", "(Array[int32]) -> int32", "a", [[0, 0]], "x = y = 3\na[0] = a[1] = x + y\n(x = 5) + x\n"
    same "a value read before an assignment in the expression", "(int32) -> int32", "x", [2], "x + (x = 10) * x\n"
    no "||=", "||= is not supported", "(bool) -> void", "a", "a ||= true\n"
    no "&&=", "&&= is not supported", "(bool) -> void", "a", "a &&= true\n"
    no "a, b =", "one assignment per line", "() -> int32", "", "a, b = 1, 2\na\n"
    same "if elsif else", "(int32) -> int32", "a", [5], "if a < 0\n  -1\nelsif a == 0\n  0\nelsif a < 6\n  r = a * 2\n  r + 1\nelse\n  9\nend\n"
    same "unless else", "(int32) -> int32", "a", [5], "unless a == 5\n  1\nelse\n  2\nend\n"
    same "after a statement", "(int32) -> int32", "a", [5], "x = 1\nx = 2 if a > 3\nx += 4 unless a > 3\nx += 1 while x < 10\nx -= 3 until x < 5\nx\n"
    same "? :", "(int32) -> int32", "a", [-5], "b = a < 0 ? -a : a\n(b > 3 ? b * 1000000000 : 1) >> 10\n"
    same "if as a value", "(int32) -> int32", "a", [-5], "b = if a > 0\n  1\nelsif a == -5\n  c = 7\n  c * 2\nelse\n  3\nend\nb\n"
    no "branches of different kinds", "one branch gives", "(int32) -> void", "a", "b = a > 0 ? 1 : 2.0\n"
    no "a value that can be nil", "give both branches a value", "(int32) -> void", "a", "b = (1 if a > 0)\n"
    same "break and next", "(int32) -> int32", "n", [20], "i = 0\ns = 0\nwhile true\n  i += 1\n  next if i % 2 == 0\n  break if i > n\n  s += i\nend\ns\n"
    same "until, in a loop", "(int32) -> int32", "n", [4], "s = 0\nuntil n == 0\n  j = 0\n  until j == n\n    j += 1\n    s += j\n    break if s > 1000\n  end\n  n -= 1\nend\ns\n"
    no "break with a value", "break with a value", "() -> void", "", "while true\n  break 1\nend\n"
    no "begin end while", "begin ... end while", "() -> void", "", "i = 0\nbegin\n  i += 1\nend while i < 3\n"
    same "return", "(int32) -> int32", "a", [5], "return 1 if a < 3\nwhile true\n  return a if a > 7\n  a += 1\nend\n"
    same "return in void", "(Array[int32]) -> void", "a", [[1]], "return if a[0] == 1\na[0] = 5\n"
    no "return without a value", "return needs a value", "(int32) -> int32", "a", "return if a == 1\n2\n"
    no "an end without a value", "can end here without a value", "(int32) -> int32", "a", "a = 1 if a == 1\n"
    no "a loop at the end", "can end here without a value", "(int32) -> int32", "a", "while a < 3\n  a += 1\nend\n"
    same "size, length", "(Array[int32], Array[float32]) -> int32", "a, b", [[1, 2], [1.0]], "a.size * 10 + b.length\n"
    same "negative indexes", "(Array[int32], int32) -> int32", "a, i", [[1, 2, 3], -3], "a[i] + a[-1] * 10\n"
    same "a uint32 and an int64 index", "(Array[int32], uint32, int64) -> int32", "a, i, j", [[1, 2, 3], 2, -3], "a[i] + a[j] * 10\n"
    same "two names for one array", "(Array[int32], Array[int32]) -> int32", "a, b", [d = [1, 2], d], "a[0] = 9\nb[0]\n"
    same "an array in a local", "() -> int32", "", [], "d = @d\nd[0] = 5\n@d[0] + d.size\n", pre: "  # @rbs @d: Array[int32]\n", iv: { "@d" => [1, 2] }
    no "an array variable assigned twice", "assigned once", "(Array[int32], Array[int32]) -> void", "a, b", "c = a\nc = b\n"
    no "an array made here", "an array cannot be made here", "() -> void", "", "a = [1, 2]\n"
    no "Array#push", "Array#push is not supported", "(Array[int32]) -> void", "a", "a.push(1)\n"
    no "Array#<<", "Array#<< is not supported", "(Array[int32]) -> void", "a", "a << 1\n"
    no "Array#each", "blocks are not supported: use while", "(Array[int32]) -> void", "a", "a.each { |x| x }\n"
    no "a float index", "an index must be an integer", "(Array[int32]) -> int32", "a", "a[1.0]\n"
    no "a String's []", "String#[] is not supported", "(String) -> void", "s", "s[0]\n"
    no "a String made here", "a String cannot be made here", "() -> void", "", "s = \"a\"\n"
    ds = "  # @rbs @d: Array[int32]\n  # @rbs @s: String\n  # @rbs @n: int32\n"
    same "a parameter returned", "(int32, Array[int32]) -> Array[int32]", "x, a", [3, [1]], "a[0] = x\na\n"
    same "a String returned", "(String, String) -> String", "s, t", ["ab", "cd"], "return t if s.getbyte(0) == 97\ns\n"
    same "an array of the object returned", "() -> Array[int32]", "", [], "@n += 1\n@d\n", pre: ds, iv: { "@n" => 1, "@d" => [4], "@s" => "x" }
    same "one array or the other", "(Array[int32], bool) -> Array[int32]", "a, b", [[1], false], "b ? 1 : 2\nif b\n  a\nelse\n  @d\nend\n", pre: ds, iv: { "@n" => 1, "@d" => [4], "@s" => "x" }
    same "an array returned to a native method", "(Array[int32]) -> Array[int32]", "a", [[1, 2]], "b = g(a)\nb[0] += b[1]\nh(a)[0] += 5\nh(b)\n",
         pre: ds + "  # @native\n  #: (Array[int32]) -> Array[int32]\n  def g(q)\n    q[1] += 1\n    q\n  end\n  # @native\n  #: (Array[int32]) -> Array[int32]\n  def h(q)\n    @n = q[0]\n    @d\n  end\n", iv: { "@n" => 1, "@d" => [4], "@s" => "x" }
    same "a method that returns one of two, as a statement", "(Array[int32]) -> int32", "a", [[1, 2]], "g(a)\na[0]\n",
         pre: ds + "  # @native\n  #: (Array[int32]) -> Array[int32]\n  def g(q)\n    return @d if q[0] > 5\n    q[0] += 1\n    q\n  end\n", iv: { "@n" => 1, "@d" => [4], "@s" => "x" }
    no "its value in a native method", "this has no value", "(Array[int32]) -> int32", "a", "b = g(a)\nb[0]\n",
       pre: ds + "  # @native\n  #: (Array[int32]) -> Array[int32]\n  def g(q)\n    return @d if q[0] > 5\n    q\n  end\n"
    no "another kind of array returned", "returns Array[int32], and this is Array[int64]", "(Array[int64]) -> Array[int32]", "a", "a\n"
    no "a number returned for an array", "is not one of its arrays or Strings", "(Array[int32]) -> Array[int32]", "a", "a[0]\n"
    no "a constant array returned", "only a parameter or an instance variable can be returned", "() -> Array[int32]", "", "K\n", pre: "  K = [1, 2]\n"
    no "an array made and returned", "an array cannot be made here", "() -> Array[int32]", "", "[1]\n"
    same "nil at the end of void", "(Array[int32]) -> void", "a", [[1]], "a[0] = 2\nnil\n"
    same "nil at the end of the branches of void", "(Array[int32], int32) -> void", "a, x", [[1], 1], "if x > 0\n  a[0] = 2\n  nil\nelsif x < -5\n  nil\nelse\n  a[0] = 3\nend\n"
    same "return nil in void", "(Array[int32], int32) -> void", "a, x", [[1], 1], "return nil if x == 1\na[0] = 2\nnil\n"
    no "nil in the middle of void", "nil is not supported", "(int32) -> void", "x", "nil\nx + 1\n"
    no "nil where a value is returned", "nil is not supported", "(int32) -> int32", "x", "return nil if x > 0\nx\n"
    two = "  # @native\n  #: (int32, float32, Array[int32]) -> int32\n  def g(x, f, a)\n    a[0] = x\n    (f * x).to_i\n  end\n"
    same "a method of the class", "(Array[int32]) -> int32", "a", [[1, 2]], "g(a[1] + 1, 1.5, a) + a[0]\n", pre: two
    same "arguments are read in order", "(int32, Array[int32]) -> int32", "x, a", [2, [0]], "g(x, 2.0, a) + g(x, (x = 7).to_f, a) * 100\n", pre: two
    no "self.", "self is not supported", "(Array[int32]) -> int32", "a", "self.g(1, 1.5, a)\n", pre: two
    no "too few arguments", "takes 3 arguments, not 1", "() -> int32", "", "g(1)\n", pre: two
    no "a method without the mark", "h is not a \"# @native\" method", "() -> int32", "", "h\n", pre: "  def h\n    1\n  end\n"
    no "a method that was refused", "it calls bad, which was refused", "() -> int32", "", "bad\n", pre: "  # @native\n  #: () -> int32\n  def bad\n    nil\n  end\n"
    no "recursion", "recursion is not supported", "(int32) -> int32", "n", "n < 1 ? 1 : m(n - 1)\n"
    no "recursion through another method", "recursion is not supported", "(int32) -> int32", "n", "n < 1 ? 1 : r(n - 1)\n", pre: "  # @native\n  #: (int32) -> int32\n  def r(n)\n    m(n)\n  end\n"
    no "a method of Kernel", "rand is not a", "() -> int32", "", "rand(3)\n"
    kon = "  A = 3\n  B = -A * (1 << 4)\n  F = 0.5\n  T = [1, B, 0x7fffffff].freeze\n  W = [1, 1 << 40]\n  G = [0, 0.5, 1]\n  OUT = X\n".sub("  OUT = X\n", "")
    same "constants", "(int32) -> int64", "i", [1], "A + B + T[i] + T[-1] + W[1] + T.size + (F + G[1] + G[2]).to_i\n", pre: kon
    err "outside a constant array", ["IndexError", 1, 3], "(int32) -> int32", "i", [3], "T[i]\n", pre: kon
    no "a constant array written", "is a constant", "() -> void", "", "T[0] = 1\n", pre: kon
    no "a constant of somewhere else", "NOWHERE is not a constant of this class", "() -> int32", "", "NOWHERE\n"
    no "A::B", "without ::", "() -> int32", "", "Foo::BAR\n"
    no "a constant that is computed", "a constant must be made of", "() -> int32", "", "R\n", pre: "  R = [1, 2].sum\n"
    same "the last expression is the result", "(int32) -> int32", "a", [4], "a + 1\na + 2\n"
    same "an integer and a float make a float", "(int32, float32) -> float32", "a, b", [3, 0.5], "a * b + 1 - a / 2.0\n"
    gives "int64 to float32 is rounded once", "f1p60", "(int64) -> float32", "a", [2**60 + 1], "a.to_f\n"
    [["b = nil", "nil is not supported"], ["self", "self is not supported"], [":a", "a Symbol is not supported"],
     ["{}", "a Hash is not supported"], ["(1..2)", "a Range is not supported"], ["$a", "a global variable"],
     ["yield", "yield is not supported"], ["case 1 when 1 then 2 end", "case is not supported"],
     ["for i in 1..2 do end", "for is not supported"], ["begin; 1; rescue; 2; end", "begin, rescue"],
     ["->(x) { x }", "this is not supported"], ["3.times { }", "blocks are not supported"], ["@@a", "this is not supported"],
     ["1&.abs", "&. is not supported"], ["+a", "+@ on an integer"], ["a.nil?", "nil? on an integer"],
     ["\"\#{a}\"", "a String cannot be made here"], ["a.zero?", "zero? on an integer"], ["puts a", "puts is not a"]].each do |code, why|
      no code, why, "(int32) -> void", "a", "#{code}\n"
    end
    no "a default argument", "only plain parameters", "(int32) -> void", "a = 1", "a\n"
    no "a keyword", "only plain parameters", "(int32) -> void", "a:", "a\n"
    no "rescue in the method", "rescue and ensure", "() -> void", "", "1\nrescue\n2\n"
    no "a variable that can be nil", "x can be nil here", "(int32) -> int32", "a", "x = 1 if a > 0\nx\n"
    no "a variable set in a loop that may not run", "x can be nil here", "(int32) -> int32", "a", "while a > 0\n  x = 1\n  a -= 1\nend\nx\n"
    same "a variable set on every path", "(int32) -> int32", "a", [1], "if a > 0\n  x = 1\nelsif a < -5\n  return 3\nelse\n  x = 2\nend\nx\n"
    no "deep nesting", "nested too deeply", "(int32) -> void", "a", "#{"(" * 120}a#{" + 1)" * 120}\n"
    no "a method defined twice", "defined more than once", "() -> int32", "", "1\n", pre: "  def m\n    2\n  end\n"

    # ---- 5. where it differs from mruby (widths and floats are above)
    gives "single precision", "f11184811p-25", "() -> float32", "", [], "1.0 / 3.0\n"
    err "an index outside, read", ["IndexError", 1, 2, "C#m line L: index 2 is outside a"], "(Array[int32]) -> int32", "a", [[1, 2]], "a[2]\n"
    err "a negative index outside", ["IndexError", 1, -3], "(Array[int32]) -> int32", "a", [[1, 2]], "a[-3]\n"
    err "an int64 index outside", ["IndexError", 1, 2**32], "(Array[int32], int64) -> int32", "a, i", [[1, 2], 2**32], "a[i]\n"
    err "a negative int64 index outside", ["IndexError", 1, -2**63], "(Array[int32], int64) -> int32", "a, i", [[1, 2], -2**63], "a[i]\n"
    err "an empty array", ["IndexError", 1, 0], "(Array[int32]) -> int32", "a", [[]], "a[0]\n"
    err "getbyte outside", ["IndexError", 1, 1], "(String) -> int32", "s", ["a"], "s.getbyte(1)\n"
    err "setbyte outside", ["IndexError", 1, -2], "(String) -> void", "s", ["a"], "s.setbyte(-2, 1)\n"
    err "an index outside, written", ["IndexError", 1, 2, nil, " | [i1,i2]"], "(Array[int32]) -> void", "a", [[1, 2]], "a[2] = 1\n"
    err "division by 0", ["ZeroDivisionError", 1, 0, "C#m line L: divided by 0"], "(int32) -> int32", "a", [0], "5 / a\n"
    err "remainder by 0", ["ZeroDivisionError", 1, 0], "(int64) -> int64", "a", [0], "5 % a\n"
    err "division by the literal 0", ["ZeroDivisionError", 1, 0], "(int32) -> int32", "a", [1], "a / 0\n"

    # ---- 6. stopping
    gives "a loop is stopped, the ivars stay", "stopped | i1 |", "() -> void", "", [], "@a = 5\nwhile true\nend\n", pre: ivs, iv: { "@a" => 1 }, stop: 0
    gives "a running loop is stopped", "stopped | i1 |", "() -> void", "", [], "while true\n  @a = (@a + 1) & 0xffff\n  next\nend\n", pre: ivs, iv: { "@a" => 1 }, stop: 20
    gives "a loop in a method it calls", "stopped", "() -> int32", "", [], "g\n1\n", pre: "  # @native\n  #: () -> void\n  def g\n    until false\n    end\n  end\n", stop: 0

    # ---- found by test/fuzz.rb, or while writing the compiler
    same "the result of a method put into an ivar that it changes", "() -> void", "", [], "@a = g(5)\n", pre: "  # @rbs @a: int32\n  # @native\n  #: (int32) -> int32\n  def g(x)\n    @a = 3\n    x * 2\n  end\n", iv: { "@a" => 1 }
    gives "sqrt of -0.0 is -0.0, as in mruby", "f-0", "(float32) -> float32", "x", [-0.0], "Math.sqrt(x)\n"
    same "x == x, and a place that is not reached", "(int32) -> int32", "x", [2], "while true\n  break if x == x\n  next\n  x += 1\nend\nreturn 5 if x < x\nx\n"
    same "x += 1 at the limit keeps x until it fits", "(int32) -> int32", "x", [big - 2], "x += 1\nx\n"
  end
end
