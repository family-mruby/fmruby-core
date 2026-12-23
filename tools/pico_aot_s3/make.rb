#!/usr/bin/env ruby
# The first check of machine code in PSRAM on the ESP32-S3 (doc/pico_aot/report/m4a.md).
#
#   PAOT_IMAGE=<docker image> ruby tools/pico_aot_s3/make.rb       before the firmware is built
#
# Makes in tmp/pico_aot/s3: s3check.app.rb and .toml, s3check.paot (its marked
# methods, made by the S3's gcc), and tmp/pico_aot/flash_unit.c, the same
# methods under other class names, which a firmware built with FMRB_PICO_AOT=2
# after this has in its flash. The app runs each as Ruby, from the flash and
# from PSRAM, and prints lines that begin with "S3CHECK" on the serial line
# (also in /tmp/s3check.txt).
require "fileutils"
require "open3"

ROOT = File.expand_path("../..", __dir__)
GEM = "#{ROOT}/lib/gems/mruby-pico-aot"
OUT = "#{ROOT}/tmp/pico_aot/s3"
ENV["PAOT_BUILD"] ||= "#{ROOT}/tmp/pico_aot/build"
ENV["PAOT_PRISM"] ||= "#{ROOT}/components/picoruby-esp32/picoruby/mrbgems/mruby-compiler/lib/prism"
abort "s3check: PAOT_IMAGE is not set, and there is no xtensa-esp32s3-elf-gcc" unless
  ENV["PAOT_IMAGE"] || system("command -v xtensa-esp32s3-elf-gcc > /dev/null")
FileUtils.mkdir_p(OUT)

SMALL = <<~'RUBY'
  class Small
    # @rbs @angle: float32
    # @rbs @sum: float32
    # @rbs @out: float32

    def initialize
      @angle = 0.0
      @sum = 0.0
      @out = 0.0
    end

    # @native
    #: (int32) -> int32
    def nop(n)
      n
    end

    # One step of a controller: the angle from two sensors, then PID
    # @native
    #: (float32, float32) -> float32
    def control(gyro, tilt)
      @angle = 0.98 * (@angle + gyro * 0.005) + 0.02 * tilt
      @sum = @sum + @angle * 0.005
      @sum = 10.0 if @sum > 10.0
      @sum = -10.0 if @sum < -10.0
      @out = 25.0 * @angle + 4.0 * @sum + 0.6 * gyro
      @out
    end

    # @native
    #: (Array[int32], int32) -> int32
    def at(a, i)
      a[i]
    end
  end
RUBY
BOTH = File.read("#{GEM}/test/subjects/fft_q15.rb") + "\n" + SMALL

def named(prefix) = BOTH.gsub(/^class (\w+)/) { "class #{prefix}#{$1}" }
def unmarked(text) = text.gsub(/^ *# @native\n *#:.*\n/, "")

app = named("Psram") + unmarked(named("Flash")) + unmarked(named("Ruby")) + <<~'RUBY'
  class S3CheckApp < FmrbApp
    N = 512

    def on_create
      @step = 0
      @text = ""
    end

    def say(s)
      puts "S3CHECK #{s}"
      @text += s + "\n"
    end

    # us a call, less the loop's own time
    def per_call(n)
      t = Machine.uptime_us
      i = 0
      while i < n
        i += 1
      end
      loop_us = Machine.uptime_us - t
      t = Machine.uptime_us
      yield n
      (Machine.uptime_us - t - loop_us) * 100 / n / 100.0
    end

    def fft(name, c, n)
      f = c.new(N)
      wave = "\x00" * (N * 2)
      i = 0
      while i < N
        v = (Math.sin(i * 0.2) * 9000 + Math.sin(i * 0.77) * 5000).to_i & 0xFFFF
        wave.setbyte(i * 2, v & 0xFF)
        wave.setbyte(i * 2 + 1, v >> 8)
        i += 1
      end
      f.load(wave)
      t = Machine.uptime_us
      f.run(1)
      first = Machine.uptime_us - t
      t = Machine.uptime_us
      f.run(n)
      us = (Machine.uptime_us - t) / n
      out = f.magnitudes_bytes
      sum = 7
      i = 0
      while i < out.bytesize
        sum = (sum * 31 + out.getbyte(i)) & 0xFFFFFF
        i += 1
      end
      say "fft #{name}: #{us} us, the first #{first} us, sum #{sum}"
    end

    def small(name, c)
      s = c.new
      nop = per_call(2000) { |n| i = 0; while i < n; s.nop(i); i += 1; end }
      ctl = per_call(2000) { |n| i = 0; while i < n; s.control(1.5, 0.25); i += 1; end }
      say "small #{name}: nop #{nop} us, control #{ctl} us, last #{(s.control(1.5, 0.25) * 1000).round}"
    end

    def on_update
      @step += 1
      case @step
      when 1
        say "begin: PicoAOT #{Object.const_defined?(:PicoAOT)}"
        fft("ruby", RubyFftCoreQ15, 1)
      when 2, 3, 4
        fft("flash", FlashFftCoreQ15, 20)
        fft("psram", PsramFftCoreQ15, 20)
      when 5, 6, 7
        small("ruby", RubySmall)
        small("flash", FlashSmall)
        small("psram", PsramSmall)
      when 8
        r = begin
          PsramSmall.new.at([1, 2, 3], 5)
        rescue => e
          "#{e.class}: #{e.message}"
        end
        say "error: #{r}"
        say "stats: #{PicoAOT.stats.size}" if Object.const_defined?(:PicoAOT)
        say "end"
        File.open("/tmp/s3check.txt", "w") { |f| f.write(@text) }
      end
      @step > 8 ? 1000 : 50
    end
  end
RUBY
File.write("#{OUT}/s3check.app.rb", app)
File.write("#{OUT}/s3check.app.toml", "app_screen_name = \"S3Check\"\ndefault_window_mode = \"window\"\ndefault_window_width = 120\ndefault_window_height = 60\n")
File.write("#{OUT}/flash_unit.rb", named("Flash"))

def run(*cmd)
  out, st = Open3.capture2e(*cmd)
  puts out
  abort "s3check: #{cmd[1]} failed" unless st.success?
end
run(RbConfig.ruby, "#{GEM}/tools/paotblob", "#{OUT}/s3check.app.rb", "--cpu", "s3", "-o", "#{OUT}/s3check.paot", "--keep", "#{OUT}/blob")
run(RbConfig.ruby, "#{GEM}/tools/paotc", "#{OUT}/flash_unit.rb", "-o", "#{ROOT}/tmp/pico_aot/flash_unit.c")
