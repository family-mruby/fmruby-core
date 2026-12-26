# A fresh String receiver is not rooted while the argument is built. An
# interpolation has no side effect, so the pass that sequences and roots a
# call's operands (emit_operands_in_order) does not count it, and the receiver
# is held by nothing but the C argument slot. A collection while the sibling is
# built frees it, the sibling takes its place, and the call compares a String
# with itself. Every line is 0 in CRuby. The strings are long so that the
# default threshold is crossed often: a plain run already gives some non-zero
# lines (the same ones each time), and SPINEL_GC_STRESS=1 makes every line
# wrong nearly every time.

def mk(s)
  "<" + s + ">"
end

def run(a, b, t)
  bad = 0
  1000.times { bad += 1 if "<#{a}>".include?("<#{b}>") }
  puts "include?: #{bad}"
  bad = 0
  1000.times { bad += 1 if "<#{a}>".include?(mk(b)) }
  puts "include? (method argument): #{bad}"
  bad = 0
  1000.times { bad += 1 if mk(a).include?("<#{b}>") }
  puts "include? (method receiver): #{bad}"
  bad = 0
  1000.times { bad += 1 if "<#{a}>".start_with?("<#{b}>") }
  puts "start_with?: #{bad}"
  bad = 0
  1000.times { bad += 1 if "<#{a}>".index("<#{b}>") }
  puts "index: #{bad}"
  bad = 0
  1000.times { bad += 1 if "<#{a}>".split("<#{b}>").length != 1 }
  puts "split: #{bad}"
  bad = 0
  1000.times { bad += 1 if (t ? "<#{a}>" : a).include?("<#{b}>") }
  puts "conditional receiver: #{bad}"
end

run("a" * 3000, "b" * 3000, true)
