#!/usr/bin/env ruby
# The tests of mruby-pico-aot. Needs gcc, CRuby and a Prism checkout; nothing
# else of the tree around it.
#
#   ruby test/run.rb [rv32] [xtensa] [make] [language] [consts] [subjects] [binding] [fuzz] [layout] [speed]
#
#   PAOT_MRUBY      a host mruby (MRB_INT64) to compare with as well
#   PAOT_MRUBY_SRC  its source tree, for the check of the value's layout
#   PAOT_IMAGE      docker image with the ESP-IDF toolchain, for the machine code
#                   (test/machine.rb), which qemu-riscv32-static and
#                   qemu-xtensa-static run
#   PAOT_BUILD, PAOT_PRISM, CC   see tools/build.rb
#
# Without arguments: everything but speed.
require_relative "harness"
require_relative "language_cases"
Dir["#{__dir__}/{layout,consts,subjects,fuzz,binding,speed,machine,make}.rb"].each { |f| require f }

$failed = 0
def check(ok, title, detail = nil)
  return true if ok
  $failed += 1
  puts "FAIL #{title}"
  puts detail.to_s.lines.first(12).map { |l| "     #{l}" }.join if detail
  false
end

def language
  t = LanguageCases.new
  notes = Harness.compile("language", t.source)
  run = t.list.reject { |e| e.kind == :no }
  cases = run.map do |e|
    Harness::Case.new(id: e.id.to_s, cls: "C#{e.id}", meth: "m", args: e.args, iv: e.iv, void: e.void, freeze: e.freeze, stop: e.stop)
  end
  refused = notes.map { |n| n[/\A\d+: C(\d+)#m: (.*)/] ? [$1.to_i, $2] : nil }.compact.to_h
  c = Harness.run_c("language", cases)
  Harness.compile("language", t.source, opt: false)
  plain = Harness.run_c("language.plain", cases)
  cases.each { |k| check(plain[k.id] == c[k.id], "case #{k.id} without the optimization", "with:    #{c[k.id]}\nwithout: #{plain[k.id]}") }
  MACHINES.each { |m| m.compare("language", cases, c) }
  same = run.select { |e| e.kind == :same }
  text = same.map(&:source).join
  ruby = Harness.engines.to_h { |en| [en, Harness.run_ruby("language", text, cases.select { |k| same.any? { |e| e.id.to_s == k.id } }, en)] }
  t.list.each do |e|
    title = "#{e.kind} #{e.title}"
    got = c[e.id.to_s]
    if e.kind == :no
      check(refused[e.id]&.include?(e.expect), title, "wanted: #{e.expect}\ngot: #{refused[e.id].inspect}\n#{e.source}")
      next
    end
    next check(false, title, "refused: #{refused[e.id]}\n#{e.source}") if refused[e.id]
    case e.kind
    when :same
      ruby.each { |en, r| check(got == r[e.id.to_s], "#{title} (#{en})", "C:    #{got}\nRuby: #{r[e.id.to_s]}\n#{e.source}") }
      check(got.start_with?("ok"), title, "#{got}\n#{e.source}")
    when :gives
      want = [e.expect, "ok #{e.expect}"]
      f = got.gsub(/f(-?\d+)p(-?\d+)/) { m = $1.to_i; x = $2.to_i; (m /= 2; x += 1) while m.even?; "f#{m}p#{x}" }
      check(want.any? { |w| f.start_with?(w) && [nil, " "].include?(f[w.size]) }, title, "wanted: #{e.expect}\ngot: #{f}\n#{e.source}")
    when :err
      cls, line, value, message, state = e.expect
      abs = line == 0 ? 0 : line > 0 ? e.first + line - 1 : nil
      abs ||= e.first + line               # in the method before m
      head = "err #{cls} #{abs} #{value} "
      ok = got.start_with?(head)
      ok &&= got.include?(message.sub("C#", "C#{e.id}#").sub("line L", "line #{abs}")) if message
      ok &&= got.end_with?(state) if state
      check(ok, title, "wanted: #{head}#{message} #{state}\ngot: #{got}\n#{e.source}")
    end
  end
  files
  count = t.list.group_by(&:kind).transform_values(&:size)
  puts "language: #{t.list.size} cases (#{count.map { |k, v| "#{v} #{k}" }.join(", ")})"
end

# What a whole file does: notes that belong to no method, the exit status
def files
  dir = Harness::WORK
  try = lambda do |src|
    File.write("#{dir}/file.rb", src)
    Open3.capture2e(PaotBuild.paotc, "#{dir}/file.rb", "-o", "#{dir}/file.c").then { |o, s| [o, s.exitstatus] }
  end
  o, s = try.call("class A\n  def m(\nend\n")
  check(s == 2 && o =~ /file\.rb:\d+: /, "a file that is not Ruby", o)
  o, s = try.call("class A\n  # @native\n  #: () -> void\n\n  def m\n  end\nend\n")
  check(s == 1 && o.include?("file.rb:2: \"# @native\" and its"), "a mark that is not right above def", o)
  o, s = try.call("class A\n  # @native\n  #: () -> void\n  def self.m\n  end\nend\n")
  check(s == 1 && o.include?("only instance methods"), "def self.", o)
  o, s = try.call("# @native\n#: (int32) -> int32\ndef top(x)\n  x\nend\nmodule M\n  class B\n    # @native\n    #: () -> void\n    def m\n    end\n  end\nend\n")
  c = File.read("#{dir}/file.c")
  check(s == 0 && c.include?("\"M::B\"") && c.include?("Object#top"), "top level and nested classes", o + c)
  o, s = try.call("class A\n  # @native\n  #: () -> int32\n  def bad\n    nil\n  end\n\n  # @native\n  #: () -> int32\n  def good\n    1\n  end\nend\n")
  check(s == 1 && o.include?("file.rb:5: A#bad: nil is not supported") && File.read("#{dir}/file.c").include?("A#good"),
        "one refused method does not stop the others", o)
end

what = ARGV.empty? ? %w[layout rv32 xtensa make language consts subjects binding fuzz] : ARGV
start = Process.clock_gettime(Process::CLOCK_MONOTONIC)
puts "pico_aot: no PAOT_MRUBY, comparing with CRuby only" unless Harness::MRUBY
PaotBuild.paotc
what.each { |w| send(w) }
MACHINES.each(&:report)
puts "pico_aot: #{$failed == 0 ? "ok" : "#{$failed} FAILED"} (#{(Process.clock_gettime(Process::CLOCK_MONOTONIC) - start).round(1)} s)"
exit($failed == 0 ? 0 : 1)
