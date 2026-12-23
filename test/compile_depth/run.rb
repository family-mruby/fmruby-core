#!/usr/bin/env ruby
# Host test: source nested deeper than the compile stack holds is a syntax
# error with its line, not a stack overflow (doc/reference/compile_stack.md;
# lib/upstream/patch/compiler/*-stack-check.patch). Builds Prism and
# mruby-compiler from the submodule with the host gcc and compiles many kinds
# of nesting on a small stack. Two things are looked at: no depth uses the end
# of the stack, and whatever fits in the usable part is still accepted. A form
# that recurses without a check shows as the first, so a Prism that brings a
# new recursion is noticed here.
#
#   ruby test/compile_depth/run.rb        (or: rake compile_depth:test)
require "fileutils"
require "open3"
require "rbconfig"

ROOT = File.expand_path("../..", __dir__)
SUBMODULE = "#{ROOT}/components/picoruby-esp32/picoruby/mrbgems/mruby-compiler"
MRUBY = "#{ROOT}/components/picoruby-esp32/picoruby/mrbgems/picoruby-mruby/lib/mruby"
WORK = "#{ROOT}/tmp/compile_depth"
COMPILER = "#{WORK}/compiler"          # a copy, with our diffs applied
PRISM = "#{COMPILER}/lib/prism"
PATCHES = Dir["#{ROOT}/lib/upstream/patch/compiler/*.patch"].sort
TEMPLATES = %w[ext/prism/api_node.c include/prism/ast.h include/prism/internal/diagnostic.h
               src/diagnostic.c src/node.c src/tokens.c src/serialize.c src/json.c src/prettyprint.c].freeze
# The frames of x86-64 are larger than the boards' (32 KB + 6 KB there)
USABLE = 48 * 1024
RESERVE = 9 * 1024
LEFT = 3 * 1024                        # what must stay untouched below the deepest use
DEPTHS = [5, 10, 15, 20, 30, 50, 100, 200, 300, 1000, 3000].freeze

abort "compile_depth: no compiler at #{SUBMODULE} (git submodule update --init --recursive)" unless File.exist?("#{SUBMODULE}/lib/prism/src/prism.c")

def run(*cmd, chdir: ROOT)
  out, st = Open3.capture2e(*cmd, chdir: chdir)
  abort "compile_depth: failed: #{cmd.join(" ")}\n#{out.lines.first(30).join}" unless st.success?
end

# The submodule has the diffs already where rake setup ran; a fresh checkout
# (CI) does not, so they are applied to the copy. The copy is inside this
# repository: git apply is told where it is from the top.
def copy_compiler
  %w[src include lib/prism/src lib/prism/include lib/prism/templates lib/prism/config.yml].each do |e|
    FileUtils.mkdir_p(File.dirname("#{COMPILER}/#{e}"))
    FileUtils.cp_r("#{SUBMODULE}/#{e}", "#{COMPILER}/#{e}")
  end
  PATCHES.each do |patch|
    dir = File.basename(patch).start_with?("prism-") ? PRISM : COMPILER
    prefix = IO.popen(["git", "-C", dir, "rev-parse", "--show-prefix"], err: File::NULL, &:read).strip.chomp("/")
    at = prefix.empty? ? [] : ["--directory=#{prefix}"]
    apply = ->(*a) { system("git", "apply", *at, *a, patch, chdir: dir, out: File::NULL, err: File::NULL) }
    apply.("--reverse", "--check") || apply.() || abort("compile_depth: #{patch} does not apply")
  end
end

def build
  exe = "#{WORK}/depth"
  inputs = Dir["#{SUBMODULE}/{,lib/prism/}{src,include,templates}/**/*"].select { |f| File.file?(f) } +
           ["#{SUBMODULE}/lib/prism/config.yml", "#{__dir__}/depth.c", __FILE__, *PATCHES]
  return exe if File.exist?(exe) && inputs.all? { |f| File.mtime(f) <= File.mtime(exe) }
  FileUtils.rm_rf(WORK)
  FileUtils.mkdir_p("#{WORK}/obj")
  copy_compiler
  TEMPLATES.each do |t|
    FileUtils.mkdir_p(File.dirname("#{WORK}/prism/#{t}"))
    run(RbConfig.ruby, "templates/template.rb", t, "#{WORK}/prism/#{t}", chdir: PRISM)
  end
  generated = TEMPLATES.grep(/\Asrc/).map { |t| "#{WORK}/prism/#{t}" }
  names = generated.map { |f| File.basename(f) }
  sources = generated + Dir["#{PRISM}/src/*.c"].reject { |f| names.include?(File.basename(f)) } +
            Dir["#{COMPILER}/src/*.c"] + ["#{__dir__}/depth.c"]
  flags = %W[-std=gnu11 -Os -w -DPRISM_XALLOCATOR -DPRISM_BUILD_MINIMAL -DPRISM_DEPTH_MAXIMUM=256 -DNDEBUG -DMRB_INT64
             -I#{COMPILER}/include -I#{WORK}/prism/include -I#{PRISM}/include -I#{MRUBY}/include]
  queue = sources.each_with_index.map { |c, i| [c, "#{WORK}/obj/#{i}_#{File.basename(c)}.o"] }
  objects = queue.map(&:last)
  Array.new(8) { Thread.new { while (c, o = queue.shift) do run("gcc", *flags, "-c", c, "-o", o) end } }.each(&:join)
  run("gcc", *objects, "-lm", "-o", exe)
  exe
end

around = ->(open, middle, close) { ->(n) { open * n + middle + close * n } }
FORMS = {
  "parentheses" => around.("(", "1", ")"), "sum" => around.("(a + ", "1", ")"),
  "array" => around.("[", "1", "]"), "hash" => around.("{ k: ", "1", " }"),
  "if" => around.("if a > 0\n", "a\n", "end\n"), "while" => around.("while a\n", "a\n", "end\n"),
  "for" => around.("for b in a\n", "a\n", "end\n"), "case" => around.("case a\nwhen 1\n", "a\n", "end\n"),
  "begin" => around.("begin\n", "a\n", "rescue\n1\nend\n"), "def" => around.("def f\n", "a\n", "end\n"),
  "class" => around.("class << self\n", "a\n", "end\n"), "do block" => around.("a.each do |b|\n", "a\n", "end\n"),
  "brace block" => around.("a.map { ", "a", " }"), "lambda" => around.("-> { ", "a", " }"),
  "call" => around.("f(", "a", ")"), "call with receiver" => around.("a.f(", "a", ")"),
  "command" => around.("f ", "a", ""), "splat" => around.("f(*", "a", ")"), "yield" => around.("yield(", "a", ")"),
  "index" => around.("a[", "a", "]"), "interpolation" => around.('"#{', "a", '}"'),
  "not" => around.("!", "a", ""), "assignment" => around.("b = ", "a", ""), "||=" => around.("b ||= ", "a", ""),
  "ternary" => around.("a ? ", "a", " : 1"), "defined?" => around.("defined?(", "a", ")"),
  "default argument" => around.("def f(b = ", "a", ") = 1"), "multiple assignment" => ->(n) { "(b, " * n + "c" + ")" * n + " = a" },
  "block parameters" => ->(n) { "a.each { |" + "(" * n + "b, c" + ")" * n + "| 1 }" },
  "array pattern" => ->(n) { "case a\nin " + "[" * n + "b" + "]" * n + "\n1\nend" },
  "hash pattern" => ->(n) { "case a\nin " + "{k: " * n + "b" + "}" * n + "\n1\nend" },
  "pattern in parentheses" => ->(n) { "case a\nin " + "(" * n + "1" + ")" * n + "\n1\nend" },
  "regexp group" => ->(n) { "a = /" + "(" * n + "b" + ")" * n + "/" },
  "regexp set" => ->(n) { "/" + "[" * n + "b" + "]" * n + "/ =~ a" },
  # loops in the parser, recursion after it
  "method chain" => around.("", "a", ".f"), "sum without parentheses" => around.("", "a", " + a"),
  "&&" => ->(n) { "if a" + " && a" * n + "\n1\nend" }, "elsif" => ->(n) { "if a\n1\n" + "elsif a\n1\n" * n + "end" },
  "if modifier" => around.("", "a", " if a"), "rescue modifier" => around.("", "a", " rescue a"),
  "alternatives" => ->(n) { "case a\nin 1" + " | 2" * n + "\n1\nend" },
  "defined? of a chain" => ->(n) { "defined?(a" + ".f(1)" * n + ")" },
  # never closed
  "open parentheses" => around.("(", "", ""), "open brackets" => around.("[", "", ""), "open blocks" => around.("{ a do\n", "", "")
}.freeze
TOO_DEEP = /nesting too deep|too complex|parse depth limit over/

exe = build
cases = FORMS.flat_map { |name, f| DEPTHS.map { |n| [name, n, "class X\n  def m(a)\n    #{f.(n)}\n  end\nend\n"] } }
compile = lambda do |usable, reserve|
  out, st = Open3.capture2(exe, usable.to_s, reserve.to_s, stdin_data: cases.map(&:last).join("\0"))
  lines = out.scrub.lines.map { |l| l.chomp.split(" ", 5) }
  abort "compile_depth: stopped (#{st}) at #{cases[lines.size]&.first(2)&.join(" ")}" unless st.success? && lines.size == cases.size
  lines
end
free = compile.(4 << 20, 0)            # room for all: what each needs
small = compile.(USABLE, RESERVE)

failed = 0
fail_with = ->(c, why) { failed += 1; puts "FAIL #{c[0]} #{c[1]}: #{why}" }
deepest = refused = 0
cases.zip(free, small) do |c, (ok, need, *), (got, used, _, line, message)|
  deepest = [deepest, used.to_i].max
  fail_with.(c, "#{used} bytes of stack, #{USABLE + RESERVE} there") if used.to_i > USABLE + RESERVE - LEFT
  next if got == "OK" || ok == "NG" && need.to_i <= USABLE
  refused += 1
  fail_with.(c, "refused (#{message}), but needs only #{need} bytes") if need.to_i <= USABLE
  fail_with.(c, "refused without a line or as something else: #{line} #{message}") unless line.to_i.positive? && message =~ TOO_DEEP
end
fail_with.(["all", ""], "nothing was refused: is pm_stack_low() asked?") if refused.zero?
puts "compile_depth: #{cases.size} sources, #{refused} too deep, deepest stack #{deepest} of #{USABLE + RESERVE} bytes, #{failed} failures"
exit(failed.zero? ? 0 : 1)
