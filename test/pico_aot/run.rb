#!/usr/bin/env ruby
# Test of main/app/fmrb_app_native.c: machine code for the files an app
# requires (doc/pico_aot/language.md). The P4's libmruby (a build for the P4 has
# made it), the real Sandbox and Kernel#require, the compiler and the machine
# code it makes, run by qemu-riscv32-static with stand-ins for the OS (app.c).
# Each app runs as Ruby, as machine code and verifying, and says the same.
#
#   ruby test/pico_aot/run.rb        (or: rake pico_aot:test)
#
# The gcc is riscv32-esp-elf-gcc on PATH, or the one in the docker image
# FMRB_BUILD_IMAGE. Skipped, saying so, without it, qemu or the P4's libmruby.
require "fileutils"
require "open3"
require "zlib"

ROOT = File.expand_path("../..", __dir__)
GEM = "#{ROOT}/lib/gems/mruby-pico-aot"
require "#{GEM}/tools/sources"
WORK = "#{ROOT}/tmp/pico_aot/app"
PICORUBY = "#{ROOT}/components/picoruby-esp32/picoruby"
ENV["PAOT_PRISM"] ||= "#{PICORUBY}/mrbgems/mruby-compiler/lib/prism"
LIB = "#{PICORUBY}/build/esp32p4/lib/libmruby.a"
QEMU = "qemu-riscv32-static"
GCC = "riscv32-esp-elf-gcc"
IMAGE = ENV["FMRB_BUILD_IMAGE"]
STUBS = %w[esp_cache esp_heap_caps esp_memory_utils esp_rom_crc fmrb_app fmrb_app_meta fmrb_attr fmrb_hal fmrb_hal_file fmrb_hal_time
           fmrb_log fmrb_mem fmrb_printf fmrb_rtos fmrb_toml sdkconfig soc/soc_caps].freeze
found = ->(tool) { system("command -v #{tool} > /dev/null 2>&1") }

def skip(why)
  puts "pico_aot, required files: skipped, #{why}"
  exit
end

skip("no #{QEMU}") unless found.(QEMU)
skip("no libmruby of the P4 (a build for the P4 makes it)") unless File.exist?(LIB)
local = found.(GCC)
skip("no #{GCC}, and no docker image to run it in") unless local || (IMAGE && system("docker", "image", "inspect", IMAGE, out: File::NULL, err: File::NULL))

$failed = 0
$checks = 0
def check(ok, title, detail = "")
  $checks += 1
  return if ok
  $failed += 1
  puts "FAIL #{title}", detail.to_s.lines.first(40).map { |l| "     #{l}" }.join
end

# ---- the program ------------------------------------------------------------

SOURCES = ["#{ROOT}/main/app/fmrb_app_native.c", "#{ROOT}/components/fmrb_common/include/fmrb_app_native.h", "#{__dir__}/app.c", "#{__dir__}/stub.h",
           "#{GEM}/test/board_run.c", *PaotSources[:bind, :const, *PaotSources::MAKE, :esp32].map { |f| "#{GEM}/#{f}" },
           *Dir["#{GEM}/{include,src,compiler,backends,ports/esp32}/**/*.h"]].freeze
EXE = "#{WORK}/app.exe"
unless File.exist?(EXE) && [*SOURCES, LIB, __FILE__].all? { |f| File.mtime(f) <= File.mtime(EXE) }
  FileUtils.rm_rf(WORK)
  FileUtils.mkdir_p("#{WORK}/stubs/soc")
  FileUtils.cp(SOURCES, WORK)
  STUBS.each { |h| File.write("#{WORK}/stubs/#{h}.h", "#include \"stub.h\"\n") }
  # mruby's ABI and the places of its headers, as the library was compiled
  flags = File.read("#{PICORUBY}/build/esp32p4/mrbgems/picoruby-require/gem_init.o.flags")[/^flags: (.*)/, 1]
  defs = flags.scan(/-D\S+/).reject { |d| d.include?('"') }.uniq.join(" ")
  File.write("#{WORK}/build.sh", <<~SH)
    set -e
    P=${1}
    I=$(for d in ../include ../mrbgems/mruby-compiler/include prism/include ../mrbgems/mruby-compiler/lib/prism/include ../mrbgems/picoruby-mruby/lib/mruby/include ../mrbgems/picoruby-mruby/include ../mrbgems/picoruby-mruby/lib/mruby/mrbgems/mruby-task/include esp32p4/include; do echo -I$P/build/$d; done)
    ls *.c | xargs -P 8 -I{} #{GCC} -march=rv32imafc_zicsr_zifencei -mabi=ilp32f -std=gnu11 -Os -Wall -Wno-prio-ctor-dtor -ffunction-sections #{defs} -I. -Istubs $I -c {}
    #{GCC} -march=rv32imafc_zicsr_zifencei -mabi=ilp32f -nostartfiles -static -Wl,-e,_start -Wl,--gc-sections *.o $P/build/esp32p4/lib/libmruby.a -lm -o app.exe
  SH
  cmd = local ? ["sh", "build.sh", PICORUBY] :
    ["docker", "run", "--rm", "-u", "#{Process.uid}:#{Process.gid}", "-e", "HOME=/tmp", "-v", "#{PICORUBY}:/picoruby:ro", "-v", "#{WORK}:/work", "-w", "/work",
     "--entrypoint", "bash", IMAGE, "-c", ". $IDF_PATH/export.sh > /dev/null 2>&1; sh build.sh /picoruby"]
  out, st = Open3.capture2e(*cmd, chdir: WORK)
  abort "pico_aot, required files: the test program is not made\n#{out.lines.first(60).join}" unless st.success?
end

# ---- the apps ---------------------------------------------------------------

# { "main.app.rb" => text, ... }. In a class body "#n types" stands for a mark.
DIR = "#{WORK}/apps"
PRELUDE = "#{WORK}/prelude.rb"
File.write(PRELUDE, <<~'RUBY')
  class File
    def initialize(path) = @path = path
    def read = T.read(@path)
    def close = nil
    def self.open(path, mode) = new(path)
    def self.file?(path) = T.file?(path)
    def self.dirname(path) = path[0, path.rindex("/")]
    def self.expand_path(path, dir = nil)
      return path if path.start_with?("/")
      path = path[2, path.size] while path.start_with?("./")
      "#{dir}/#{path}"
    end
  end
  class FmrbApp
    def initialize = T.attach
  end
  # what a line does, or raises
  def out(name)
    v = begin
      yield
    rescue Exception => e
      "#{e.class}: #{e.message}"
    end
    T.say("OUT #{name} #{v.inspect}")
  end
RUBY

def write(name, files)
  dir = "#{DIR}/#{name}"
  FileUtils.mkdir_p(dir)
  files.each { |f, t| File.write("#{dir}/#{f}", t.gsub(/^( *)#n (.*)$/) { "#{$1}# @native\n#{$1}#: #{$2}" }) }
  dir
end

Run = Struct.new(:out, :log, :text)
def run(dir, setting, *movable)
  text, st = Open3.capture2e("timeout", "60", QEMU, EXE, PRELUDE, "#{dir}/main.app.rb", setting, *movable)
  check(st.success? && text.include?("\nLEFT 0\n") && !text.include?("BAD"), "#{File.basename(dir)}, #{setting}: runs, and nothing is left", text)
  Run.new(text.lines.grep(/^OUT /), text.lines.grep(/^LOG /).map { |l| l.sub("LOG native: [app] ", "").chomp }, text)
end

# As Ruby, native and verifying: the same. Returns the native one.
def same(name, files)
  dir = write(name, files)
  off, on, vf = %w[off on verify].map { |s| run(dir, s) }
  check(!off.out.empty? && off.out == on.out, "#{name}: machine code gives what Ruby gives", "Ruby:\n#{off.out.join}native:\n#{on.out.join}#{on.log.join("\n")}")
  check(off.out == vf.out && vf.log.none? { |l| l.include?("verify:") } && vf.log.any? { |l| l.include?("verifying") }, "#{name}: verifying", vf.text)
  check(off.log.none? { |l| l =~ / are native| made / }, "#{name}: off", off.log.join("\n"))
  [on, dir, off]
end

def logs(r, title, *want)
  want.each { |w| check(r.log.any? { |l| w === l }, "#{title}: the log says #{w.inspect}", r.log.join("\n")) }
end

# The same bytes as paotc makes from the constants of these files
def as_paotc(r, dir, file, *files)
  txt = "#{WORK}/consts.txt"
  o, st = Open3.capture2(RbConfig.ruby, "#{GEM}/tools/paotconsts", *files.map { |f| "#{dir}/#{f}" })
  File.write(txt, o)
  img = "#{WORK}/paotc.img"
  notes, = Open3.capture2e(RbConfig.ruby, "#{GEM}/tools/paotc", "#{dir}/#{file}", "--rv32", "--consts", txt, "-o", img)
  want = format("%s %d bytes crc %08x", file, File.size(img), Zlib.crc32(File.binread(img)))
  check(st.success? && r.log.any? { |l| l.start_with?(want) }, "#{file}: the bytes of paotc", "#{want}\n#{notes}#{r.log.join("\n")}")
end

UNIT = <<~RUBY
  UNIT = 16
  module Table
    SINE = [0, 3, 7, 9]
    HALF = 0.5
  end
RUBY
BOX = <<~RUBY
  require_relative "unit"
  class Box
    #n (int32) -> int32
    def cells(n) = n * UNIT + Table::SINE[n % 4]
    #n (int32) -> float32
    def half(n) = n * Table::HALF
    #n () -> int32
    def later = LATER
  end
  LATER = 5 unless defined?(LATER)
RUBY

# Files that require files; the constants of each; the app's own file
r, dir = same("nested", "unit.rb" => UNIT, "box.rb" => BOX, "wall.rb" => <<~RUBY, "main.app.rb" => <<~RUBY)
  require_relative "box"
  class Wall
    # @rbs @n: int32
    def initialize = @n = 3
    #n (int32) -> int32
    def area(n)
      @n += n
      @n * UNIT * UNIT
    end
  end
  OUTCOME = Box.new.cells(3)       # the inner file is native by now
RUBY
  require_relative "wall"
  class App < FmrbApp
    #n (int32) -> int32
    def twice(n) = n * 2
    #n () -> int32
    def unit = UNIT
  end
  a = App.new
  w = Wall.new
  out(:twice) { a.twice(4) }
  out(:unit) { a.unit }
  out(:area) { [w.area(2), w.area(1)] }
  out(:box) { [Box.new.cells(5), Box.new.half(3), Box.new.later, OUTCOME] }
RUBY
logs(r, "nested", "unit.rb no marked methods (0 us)", /\Abox\.rb made 3 methods, 0 stay Ruby/, "box.rb: 3 methods are native (attach 0 us)",
     "wall.rb: 1 methods are native (attach 0 us)", "the machine code: 1 methods are native (attach 0 us)",
     "line 8: App#unit stays Ruby: UNIT is not a constant of this class (in this file), and App does not exist yet")
order = r.log.grep(/ are native/).map { |l| l[/\A[^:]*/] }
check(order == ["box.rb", "wall.rb", "the machine code"], "nested: the inner file first", order.inspect)
as_paotc(r, dir, "box.rb", "unit.rb", "box.rb")
as_paotc(r, dir, "wall.rb", "unit.rb", "box.rb", "wall.rb")

# The rest of the ways a file can be loaded, and not
MARKED = "class %s\n  #n (int32) -> int32\n  def m(n) = n + %d\nend\n".freeze
r, = same("ways", "once.rb" => format(MARKED, "Once", 1), "again.rb" => format(MARKED, "Again", 2), "broken.rb" => format(MARKED, "Broken", 3) + "def (\n",
          "raises.rb" => format(MARKED, "Raises", 4) + "raise \"half way\" unless $second\n", "ring_a.rb" => "require_relative \"ring_b\"\n" + format(MARKED, "RingA", 5),
          "ring_b.rb" => "require_relative \"ring_a\"\n" + format(MARKED, "RingB", 6), "empty.rb" => "", "late.rb" => "T.say(\"BAD late.rb is loaded\")\nLATE = 1\n",
          "uses.rb" => <<~RUBY, "main.app.rb" => <<~RUBY)
            class Uses
              autoload :LATE, "\#{__dir__}/late.rb"
              def self.const_missing(n) = T.say("BAD const_missing \#{n}")
              #n () -> int32
              def late = LATE
              #n () -> int32
              def none = NONE
              #n () -> int32
              def ok = 1
            end
          RUBY
            class App < FmrbApp
              #n () -> int32
              def own = 1
            end
            d = __dir__
            out(:once) { [require_relative("once"), require_relative("once"), require("\#{d}/once.rb"), Once.new.m(1)] }
            out(:again) { [load("\#{d}/again.rb"), load("\#{d}/again.rb"), Again.new.m(1)] }
            out(:broken) { require_relative "broken" }
            out(:raises) { require_relative "raises" }
            out(:half) { Raises.new.m(1) }
            $second = true
            out(:second) { [require_relative("raises"), Raises.new.m(1)] }
            out(:ring) { [require_relative("ring_a"), RingA.new.m(1), RingB.new.m(1)] }
            out(:empty) { require_relative "empty" }
            out(:none) { require_relative "nowhere" }
            out(:uses) { [require_relative("uses"), Uses.new.ok] }
            out(:features) { $LOADED_FEATURES.map { |f| f.split("/").last } }
            out(:error) { $!.inspect }
            out(:own) { App.new.own }
          RUBY
%w[once ring_a ring_b raises].each { |f| check(r.log.grep(/\A#{f}\.rb: 1 methods are native/).size == 1, "ways: #{f}.rb once", r.log.join("\n")) }
check(r.log.none? { |l| l =~ /\A(again|broken|empty|late)\.rb/ }, "ways: not these", r.log.join("\n"))
logs(r, "ways", /\Auses\.rb line 6: Uses#late stays Ruby: LATE is not a constant/, /\Auses\.rb line 9: Uses#none stays Ruby: NONE is not a constant/)

# Constants, each found as Ruby finds it: the gem's own cases
look = "#{GEM}/test/consts"
source = File.read("#{look}/lookups.rb")
calls = source.scan(/^( *)(class|module|def) ([\w:]+)(\(i\))?/).each_with_object([[], []]) do |(space, kind, name, arg), (scope, list)|
  scope.slice!(space.size / 2..)
  kind == "def" ? list << "out(\"#{scope.join("::")}##{name}\") { #{scope.join("::")}.new.#{name}#{"(1)" if arg} }" : scope << name
end.last
r, dir = same("consts", "values.rb" => File.read("#{look}/values.rb"), "lookups.rb" => source, "main.app.rb" => <<~RUBY)
  require_relative "values"
  require_relative "lookups"
  #{calls.reject { |c| c.include?("#n_") }.join("\n")}
RUBY
logs(r, "consts", /\Alookups\.rb made #{calls.count { |c| !c.include?("#n_") }} methods, #{calls.count { |c| c.include?("#n_") }} stay Ruby/)
as_paotc(r, dir, "lookups.rb", "values.rb", "lookups.rb")

# movable: nothing is made
dir = write("movable", "once.rb" => format(MARKED, "Once", 1), "main.app.rb" => "require_relative \"once\"\nout(:m) { Once.new.m(1) }\n")
r = run(dir, "-", "movable")
check(r.out == ["OUT m 2\n"] && r.log == ["no marked methods (0 us)", "once.rb marked methods stay Ruby: the app is movable"], "movable", r.text)

# No memory, at every allocation of the compile; a stop; no room in the pool
short = <<~RUBY
  out(:require) { require_relative "once" }
  out(:m) { Once.new.m(1) }
  T.psram(0)
  out(:next) { [require_relative("again"), Again.new.m(1)] }
RUBY
files = { "once.rb" => format(MARKED, "Once", 1), "again.rb" => format(MARKED, "Again", 2) }
want = ["OUT require true\n", "OUT m 2\n", "OUT next [true, 3]\n"]
[1, 2, 5, 9, 14].each do |n|
  r = run(write("psram#{n}", files.merge("main.app.rb" => "T.psram(#{n})\n#{short}")), "-")
  check(r.out == want && r.log.any? { |l| l =~ /\Aonce\.rb marked methods stay Ruby: no memory .* 0 bytes left/ } && r.log.any? { |l| l.start_with?("again.rb: 1 methods are native") },
        "no memory at allocation #{n}", r.text)
end
r = run(write("pool", files.merge("main.app.rb" => "T.pool\n#{short}")), "-")
check(r.out == want && r.log.any? { |l| l.start_with?("once.rb is not used: no memory") } && r.log.any? { |l| l.start_with?("again.rb: 1 methods are native") }, "no room in the pool", r.text)
r = run(write("stop", files.merge("main.app.rb" => "T.stop(8)\nout(:require) { require_relative \"once\" }\n")), "-")
check(r.log.any? { |l| l =~ /\Aonce\.rb stopped while compiling .* 0 bytes left/ }, "stopped while compiling", r.text)

puts "pico_aot, required files: #{$failed == 0 ? "ok, #{$checks} checks" : "#{$failed} of #{$checks} FAILED"}"
exit($failed == 0 ? 0 : 1)
