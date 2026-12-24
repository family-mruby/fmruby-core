# Runs in the host mruby that test/core_ext/run.rb builds (not host Ruby).

$count = 0

# No mruby-io here: print is the core one.
def say(line)
  print line, "\n"
end
$failures = 0

def check(name, got, want)
  $count += 1
  return if got == want && got.class == want.class
  $failures += 1
  say "FAIL #{name}: got #{got.inspect}, want #{want.inspect}"
end

def raises(name, klass)
  $count += 1
  yield
  $failures += 1
  say "FAIL #{name}: nothing raised, want #{klass}"
rescue => e
  return if e.is_a?(klass)
  $failures += 1
  say "FAIL #{name}: raised #{e.class}, want #{klass}"
end

# Array#count (mruby-enum-ext)
a = [1, 2, 2, 3, nil]
check "count", a.count, 5
check "count(obj)", a.count(2), 2
check "count(nil)", a.count(nil), 1
check "count {}", a.count { |v| v && v > 1 }, 3
check "count empty", [].count, 0
check "count(obj) is ==", [1, 1.0, 2].count(1), 2

# Hash#key, merge!, to_h (mruby-hash-ext)
h = { "a" => 1, "b" => 2, "c" => 2 }
check "key", h.key(2), "b"
check "key missing", h.key(9), nil
check "key nil value", { x: nil }.key(nil), :x
m = { a: 1, b: 2 }
r = m.merge!({ b: 3, c: 4 })
check "merge! returns self", r.equal?(m), true
check "merge! contents", m, { a: 1, b: 3, c: 4 }
m.merge!({ d: 5 }, { a: 0 })
check "merge! several", m, { a: 0, b: 3, c: 4, d: 5 }
s = { a: 1, b: 2 }
s.merge!({ b: 10, c: 3 }) { |k, old, new| old + new }
check "merge! block", s, { a: 1, b: 12, c: 3 }
t = { a: 1 }
t.merge!(t)
check "merge! self", t, { a: 1 }
raises("merge! not a hash", TypeError) { {}.merge!(1) }
check "to_h", h.to_h.equal?(h), true
check "to_h block", { a: 1 }.to_h { |k, v| [v, k] }, { 1 => :a }
raises("merge! no argument", ArgumentError) { {}.merge! }

# Integer#[]
check "5[0]", 5[0], 1
check "5[1]", 5[1], 0
check "5[2]", 5[2], 1
check "bit 62", (1 << 62)[62], 1
check "negative index", 5[-1], 0
check "past the width +", 5[100], 0
check "past the width -", -1[100], 1
check "-2[0]", -2[0], 0
check "-2[1]", -2[1], 1

# nil (mruby-object-ext)
check "nil.to_i", nil.to_i, 0
check "nil.to_f", nil.to_f, 0.0
check "nil.to_h", nil.to_h, {}
check "nil.to_h is new", nil.to_h.equal?(nil.to_h), false

# Module#name
module CoreExtM; class Inner; end; end
check "String.name", String.name, "String"
check "nested name", CoreExtM::Inner.name, "CoreExtM::Inner"
check "module name", CoreExtM.name, "CoreExtM"
check "anonymous", Class.new.name, nil

# Kernel#proc
f = proc { |v| v * 2 }
check "proc", f.call(3), 6
check "proc class", f.class, Proc
raises("proc without a block", ArgumentError) { proc }

# Kernel#relinquish (no Task class in this build: only the answer)
check "relinquish", relinquish, true

# GC.reset_stat (no profiler in this build: does nothing)
check "GC.reset_stat", GC.reset_stat, nil

# Integer#round to negative digits (mruby e9063c11b)
check "15.round(-1)", 15.round(-1), 20
check "14.round(-1)", 14.round(-1), 10
check "16.round(-1)", 16.round(-1), 20
check "10.round(-1)", 10.round(-1), 10
check "-15.round(-1)", -15.round(-1), -20
check "-14.round(-1)", -14.round(-1), -10
check "-16.round(-1)", -16.round(-1), -20
check "1234.round(-2)", 1234.round(-2), 1200
check "1250.round(-2)", 1250.round(-2), 1300
check "1249.round(-2)", 1249.round(-2), 1200
check "5.round(-1)", 5.round(-1), 10
check "4.round(-1)", 4.round(-1), 0
check "15.round(0)", 15.round(0), 15
check "15.round", 15.round, 15
check "huge digits", 15.round(-30), 0
check "ceil(-1)", 15.ceil(-1), 20
check "floor(-1)", 15.floor(-1), 10

# String#sub and #gsub with multi-byte text (mruby-string-sub.patch)
t = "矢印で走る。Z で跳ぶ"
check "sub after multi-byte", t.sub("Z", "×"), "矢印で走る。× で跳ぶ"
check "sub multi-byte pattern", t.sub("矢印", "十字キー"), "十字キーで走る。Z で跳ぶ"
check "sub at the end", t.sub("跳ぶ", "x"), "矢印で走る。Z でx"
check "sub block", t.sub("走る") { |m| "<" + m + ">" }, "矢印で<走る>。Z で跳ぶ"
check "sub \\` \\& \\'", "あZい".sub("Z", "[\\`|\\&|\\']"), "あ[あ|Z|い]い"
check "sub no match", t.sub("飛", "x"), t
check "sub empty pattern", "あい".sub("", "-"), "-あい"
check "sub ASCII", "hello".sub("l", "L"), "heLlo"
check "gsub multi-byte", "あZいZう".gsub("Z", "×"), "あ×い×う"
check "gsub multi-byte pattern", "あいあいう".gsub("あ", "a"), "aいaいう"
check "gsub block", "あいあ".gsub("あ") { |m| m + m }, "ああいああ"
check "gsub empty pattern", "あbい".gsub("", "-"), "-あ-b-い-"
check "gsub empty pattern ASCII", "abc".gsub("", "-"), "-a-b-c-"
check "gsub empty string", "".gsub("", "-"), "-"
check "gsub ASCII", "hello".gsub("l", "LL"), "heLLLLo"
u = "あZい".dup
check "sub!", u.sub!("Z", "う"), "あうい"
check "gsub!", u.gsub!("う", "Z"), "あZい"
check "gsub! no match", u.gsub!("x", "y"), nil

if $failures == 0
  say "core_ext: #{$count} checks passed (Array#count, Hash#key/merge!/to_h, Integer#[], nil.to_i/to_f/to_h, Module#name, proc, relinquish, GC.reset_stat, Integer#round(-n), String#sub/gsub)"
else
  say "core_ext: #{$failures} of #{$count} checks failed"
  raise "core_ext: failed"  # no mruby-exit here; an error ends with status 1
end
