# Run by test/binding.c after binding_subject.rb. ARGV is not there: the
# files are named by the globals the runner puts before this one.
$bad = 0
$n = 0
def check(title, got, want)
  $n += 1
  return if got == want
  $bad += 1
  T.say "FAIL #{title}\n     got:    #{got.inspect}\n     wanted: #{want.inspect}"
end

def raised
  yield
  "nothing"
rescue Exception => e
  "#{e.class}: #{e.message}"
end

# "line 12" -> "line N"
def line_n(s)
  a = s.split(" line ")
  a[1..-1].each do |t|
    t[0, 1] = "" while t[0] && t[0] >= "0" && t[0] <= "9"
  end
  a.join(" line N")
end

S = Game::Ship

# ---- before attaching: what cannot be replaced
Object.__send__(:remove_const, :NotThere)
class Base
  undef_method :gone
  def args(a, b)
    a + b
  end
end
Object.__send__(:remove_const, :Moved)
class Moved
end
class Object
  def moved(a)
    a
  end
end
calls_ruby = S.new
class S
  alias old_step step
end

check "before", calls_ruby.respond_to?(:step), true
check "how many are replaced", $blob ? T.load(T.read($blob), T.read($source)) : T.attach, 25
check "why the others are not", T.logs.split("\n").sort, [
  "Base#args stays Ruby: it takes another number of arguments",
  "Base#gone stays Ruby: the class has no such method",
  "Moved#moved stays Ruby: the method is not the class's own",
  "NotThere#m stays Ruby: the class does not exist"]

# ---- calls
s = S.new
a = [1, 2]
check "result", s.step(3, a), 24
check "an argument written", a, [4, 5]
check "ivars written", [s.n, s.x], [12, [12, 2, 3]]
check "the same Array given back", s.give.equal?(s.x), true
t = "xyz"
check "a String argument given back", s.pick(t, false).equal?(t), true
check "its bytes", t, "Zyz"
check "the ivar's String given back", s.pick(t, true).equal?(s.s), true
check "float32", [s.scale(2.0), s.f, s.v == s.scale(1.0)], [0.2 .then { |x| s.v }, [1.0, 2.0, 4.5], true]
s = S.new
check "an Integer where float32 is declared", [s.scale(2), s.f], [s.v, [1.0, 2.0, 4.5]]
check "void gives nil, and an ivar only read keeps its double", [s.read_only, S.new.tap { |q| q.read_only }.v], [nil, 0.1]
check "bool", [s.flip, s.on, s.b, s.flip, s.b], [false, [true, false], false, true, true]
check "a method of the class called inside", [s.outer(1), s.n, s.x[0]], [24, 13, 25]
check "top level", top(1), 2
class Fast < S
end
check "a subclass's object", Fast.new.step(1, [0]), 22
class Slow < S
  def step(k, a)
    super(k + 1, a) + 1
  end
end
a = [0]
check "super of a subclass", [Slow.new.step(1, a), a], [23, [2]]
check "a splat", s.div(*[7, 2]), 3
check "a block given", s.div(7, 2) { 1 }, 3
check "__send__", s.__send__(:div, -7, 2), -4

# ---- visibility
check "private stays", raised { s.hidden }.split(":")[0], "NoMethodError"
check "private is callable inside", s.__send__(:hidden), s.n
check "protected stays", raised { s.guarded }.split(":")[0], "NoMethodError"
check "top level stays private", raised { 1.top(1) }.split(":")[0], "NoMethodError"

# ---- arguments
check "too few", raised { s.div(1) }, "ArgumentError: wrong number of arguments (given 1, expected 2)"
check "too many", raised { s.div(1, 2, 3) }, "ArgumentError: wrong number of arguments (given 3, expected 2)"
check "a keyword", raised { s.div(1, 2, k: 3) }, "ArgumentError: wrong number of arguments (given 3, expected 2)"
check "a String for int32", raised { s.div("a", 2) }, "TypeError: Game::Ship#div: a is not int32 (String)"
check "nil for float32", raised { s.to_int(nil) }, "TypeError: Game::Ship#to_int: a is not float32 (nil)"
check "a Float for int32", raised { s.div(1.5, 2) }, "TypeError: Game::Ship#div: a is not int32 (Float)"
check "an Array for a String", raised { s.pick([1], false) }, "TypeError: Game::Ship#pick: t is not String (Array)"
check "too wide", raised { s.div(3000000000, 2) },
      "RangeError: Game::Ship#div: 3000000000 does not fit int32 (a). Make the parameter int64 in the \"#:\" line, or mask it with & 0xffffffff"
s.n = nil
check "nil in an ivar", raised { s.step(1, [1]) }, "TypeError: Game::Ship#step: @n is not int32 (nil)"
s.n = 2**33
check "an ivar too wide", raised { s.step(1, [1]) },
      "RangeError: Game::Ship#step: 8589934592 does not fit int32 (@n). Declare it int64 in its \"# @rbs\" line, or mask it with & 0xffffffff"
s.n = 10
s.x = "abc"
check "a String in an Array's ivar", raised { s.give }, "TypeError: Game::Ship#give: @x is not Array[int32] (String)"

# ---- exceptions from inside
s = S.new
line = $line_of_range
check "RangeError", raised { s.range(1000000) },
      "RangeError: Game::Ship#range line #{line}: 5000000000000 does not fit int32 (z). Declare it \"#: int64\", or mask it with & 0xffffffff"
check "after it: numbers as before, arrays as far as it got", [s.n, s.x], [10, [55, 2, 3]]
check "ZeroDivisionError", line_n(raised { s.div(1, 0) }), "ZeroDivisionError: Game::Ship#div line N: divided by 0"
check "IndexError", line_n(raised { s.at(3) }), "IndexError: Game::Ship#at line N: index 3 is outside @x"
by = s.by_table(7.5, -2.0, 2**40 + 2**16 + 1)
check "the functions of the table", [by, s.f[0, 3]], [599_511_793_664.0, [-0.5, -3.0, 1_099_511_758_848.0]]
check "FloatDomainError", raised { s.to_int(0.0 / 0.0) }.split(":")[0], "FloatDomainError"
check "more than 64 bits", raised { s.wide(2**40) }.split(":")[0], "RangeError"
check "Math::DomainError", raised { s.root(-1.0) }.split(" ")[0], Object.const_defined?(:Math) ? "Math::DomainError:" : "ArgumentError:"
s.x[1] = nil
check "nil in an Array", line_n(raised { s.at(1) }), "TypeError: Game::Ship#at line N: @x[1] is not an Integer"
s.x[1] = 2**35
check "an element too wide", raised { s.at(1) }.split(":")[0], "RangeError"

# ---- frozen
s = S.new
a = [1].freeze
check "a frozen Array", [raised { s.step(1, a) }, a, s.n], ["FrozenError: can't modify frozen Array", [1], 10]
check "a frozen String", raised { s.pick("abc".freeze, false) }.split(":")[0], "FrozenError"
s.x.freeze
check "a frozen Array of an ivar", raised { s.give }.split(":")[0], "FrozenError"
check "a frozen Array only read", s.at(0), 1
s = S.new.freeze
check "a frozen object", [raised { s.outer(1) }.split(":")[0], s.n, s.x], ["FrozenError", 10, [1, 2, 3]]
check "a frozen object only read", s.at(0), 1

# ---- shared arrays and Strings
s = S.new
big = []
100.times { |i| big << i }
part = big[10, 50]
copy = big.dup
s.step(1000, part)
check "a part of an Array", [part[0], big[10], copy[10]], [1010, 10, 10]
s.step(1000, copy)
check "a copy of an Array", [copy[0], big[0]], [1000, 0]
a = [1, 2]
check "one Array under two names", [s.two(a, a), a], [14, [7, 14]]
a = big[0, 40]
check "the same, shared before", [s.two(a, a), a[1], big[1]], [14, 14, 1]
str = "0123456789" * 10
sub = str[0, 60]
s.pick(sub, false)
check "a part of a String", [sub[0], str[0]], ["Z", "0"]
lit = "literal text"
s.pick(lit, false)
check "a literal", lit, "Ziteral text"
s.x = big[0, 60]
other = s.x
s.give
check "an ivar's Array shared", [s.x[1], other[1], big[1]], [2, 2, 1]

# ---- stopping
s = S.new
T.stop = 30
check "stopped", [s.forever(3), s.n, s.x[0]], [nil, 10, 99]
check "stopped at once while the flag is up", s.forever(3), nil
T.stop = 0
check "and well again", s.div(9, 3), 3

# ---- redefining
class Base
  def who
    2
  end
end
check "a definition made later wins", Base.new.who, 2
check "an alias made before is Ruby", S.new.old_step(1, [2**40]), 22

# ---- statistics
check "nothing is counted", PicoAOT.stats, []
PicoAOT.count(true)
s = S.new
3.times { s.div(4, 2) }
raised { s.div(4, 0) }
s.outer(1)
check "counted", PicoAOT.stats.map { |x| x[0, 2] }, [["Game::Ship#div", 4], ["Game::Ship#outer", 1]]
a = [0] * 10000
50.times { s.step(1, a) }
st = PicoAOT.stats.find { |x| x[0] == "Game::Ship#step" }
check "timed", st[2] > 0, true
PicoAOT.count(false)
s.div(4, 2)
check "the numbers stay", PicoAOT.stats.find { |x| x[0] == "Game::Ship#div" }[1], 4

# ---- verifying
PicoAOT.verify(true)
T.logs
s = S.new
a = big[0, 40]
check "verified: result and writes, once", [s.step(3, a), s.n, a[0], big[0], s.x[0]], [100, 50, 3, 0, 50]
check "verified: aliases", [s.two(a, a), a[1]], [14, 14]
check "verified: an Array given back", s.give.equal?(s.x), true
check "verified: calls inside", [s.outer(1), s.n], [104, 53]
check "verified: bool, String", [s.flip, s.pick("abc", false)], [false, "Zbc"]
s.f = [0.1, 0.7, 1e-3]
check "verified: the Ruby result", [s.scale(0.3), s.f[0]], [0.1 * 0.3, 0.1 * 0.3]
s.cancel(1000.1, 0.01)
check "verified: a sum that cancels", T.logs, ""
check "verified: both raise", [raised { s.div(1, 0) }.split(":")[0], T.logs], ["ZeroDivisionError", ""]
check "a difference: the result", [s.half(1.0, 3), T.logs], [1.5, ""]
check "a difference by float division", [s.half(3, 3), T.logs], [2, "verify: Game::Ship#half: the result: native 2.5, Ruby 2\n"]
check "it is Ruby now, and quiet", [s.half(3, 3), T.logs], [2, ""]
check "others are not", s.div(7, 2), 3
a = [1]
check "Ruby does not raise", [s.grows(a), a], [1, [1, 1]]
check "it is logged", line_n(T.logs),
      "verify: Game::Ship#grows: native raised, Ruby did not\nverify: Game::Ship#grows line N: index 1 is outside a\n"
check "the RangeError that is to come", [s.range(1000000), s.x[0], s.n], [5000000000000, 55, 5]
check "its log", T.logs.split("\n").size, 2
s.x[0] = 1
T.stop = 1
check "stopped while verifying", [s.forever(3), s.x[0], T.logs], [nil, 1, ""]
T.stop = 0
class S
  def flip
    :mine
  end
end
s.div(1, 1)
check "a definition made later stays", s.flip, :mine
200.times { |i| s.div(i, 3); s.give; GC.start if i % 50 == 0 }
check "with the GC running", T.logs, ""
PicoAOT.verify(false)
check "off again, and native", raised { s.div(2**40, 1) }.split(":")[0], "RangeError"
check "private after all that", raised { s.hidden }.split(":")[0], "NoMethodError"

# ---- a second unit in the same VM
check "attached twice", ($blob ? T.load(T.read($blob), T.read($source)) : T.attach).is_a?(Integer), true
T.logs
check "and it works", S.new.at(1), 2

# ---- compiled files that must not be used
if $blob
  b = T.read($blob)
  src = T.read($source)
  check "another source", T.load(b, src + " "), "it was made from another version of the .rb; make it again"
  check "the same length", T.load(b, "#" + src[1..-1].sub("Game", "Gane")), "it was made from another version of the .rb; make it again"
  broken = "it is not a compiled file, or not a whole one"
  check "empty", T.load("", src), broken
  check "cut", (0..b.bytesize / 97).map { |i| T.load(b.byteslice(0, i * 97), src) }.uniq, [broken]
  check "longer", T.load(b + "x", src), broken
  got = []
  i = 40
  while i < b.bytesize
    c = b.dup
    c.setbyte(i, c.getbyte(i) ^ 0x40)
    got << T.load(c, src)
    i += 61
  end
  check "a byte changed", got.uniq, [broken]
  c = b.dup
  c.setbyte(4, 2)
  check "another version", T.load(c, src), "it was made by another version of mruby-pico-aot; make it again"
  c = b.dup
  c.setbyte(6, 1)
  check "another CPU", T.load(c, src), "it was made for another CPU"
  [24, 28, 32].each do |at|
    c = b.dup
    c.setbyte(at + 3, 0xff)
    check "a head that lies #{at}", T.load(c, src), broken
  end
end

if $bad > 0
  T.say "#{$bad} of #{$n}"
  raise "failed"
end
T.say "ok #{$n}"
