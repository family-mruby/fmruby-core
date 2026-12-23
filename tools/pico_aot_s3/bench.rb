#!/usr/bin/env ruby
# What a board with an ESP32-S3 has to show of the machine code it makes
# itself (doc/pico_aot/report/m4b.md): the times, the answers, a verified run
# and a compile that gets no memory. And s3b_loop, which never ends: it is not
# started by s3b.app.rb, since only debugd and the WiFi path can force an app
# to end (what an app can ask the kernel for is a request to stop).
#
#   ruby tools/pico_aot_s3/bench.rb [DIR with more apps ...]
#
# Makes tmp/pico_aot/s3b: s3b.app.rb, which is to be startup_app, and the apps
# it starts one after the other. Each prints lines that begin with "S3CHECK"
# and writes them to /tmp/<its name>.txt; what the firmware says of a compile
# (time, memory, stack) are its own lines, tag "native". The apps of the DIRs
# (<name>.app.rb and .toml) are taken along, in the order of their names; each
# has to write /tmp/<name>.txt at its end and stop.
require "fileutils"

ROOT = File.expand_path("../..", __dir__)
GEM = "#{ROOT}/lib/gems/mruby-pico-aot"
OUT = "#{ROOT}/tmp/pico_aot/s3b"
HOME = "/app/usr/s3b"                   # where they go on the board
FileUtils.rm_rf(OUT)
FileUtils.mkdir_p(OUT)

# The controller and the empty method are those of make.rb
SMALL = File.read("#{__dir__}/make.rb")[/^  class Small\n.*?^  end\n/m].gsub(/^  /, "")
BOTH = File.read("#{GEM}/test/subjects/fft_q15.rb") + "\n" + SMALL
APP = File.read("#{__dir__}/make.rb")[/^    N = 512\n.*?(?=^    def on_update)/m].gsub(/^  /, "")

def unmarked(text) = text.gsub(/^ *# @native\n *#:.*\n/, "")
def named(prefix) = BOTH.gsub(/^class (\w+)/) { "class #{prefix}#{$1}" }

def app(name, text, toml = "")
  File.write("#{OUT}/#{name}.app.rb", text)
  File.write("#{OUT}/#{name}.app.toml", "app_screen_name = \"#{name}\"\ndefault_window_mode = \"window\"\ndefault_window_width = 120\ndefault_window_height = 60\n#{toml}")
end

FINISH = <<~'RUBY'
  def finish(name)
    say "end #{name}"
    File.open("/tmp/#{name}.txt", "w") { |f| f.write(@text) }
    stop
  end
RUBY

check = named("Made") + unmarked(named("Ruby")) + "\nclass S3bApp < FmrbApp\n" + APP + FINISH + <<~'RUBY'
    def on_update
      @step += 1
      case @step
      when 1
        fft("ruby", RubyFftCoreQ15, 1)
      when 2, 3, 4
        fft("made", MadeFftCoreQ15, 20)
      when 5, 6, 7
        small("ruby", RubySmall)
        small("made", MadeSmall)
      when 8
        # Ruby gives nil here: verifying would call it a difference
        if NAME == "s3b_1_fft"
          r = begin
            MadeSmall.new.at([1, 2, 3], 5)
          rescue => e
            "#{e.class}: #{e.message}"
          end
          say "error: #{r}"
        end
        say "stats: #{PicoAOT.stats.map { |s| s.join(" ") }.join(", ")}" if Object.const_defined?(:PicoAOT)
        finish(NAME)
      end
      50
    end
  end
RUBY
app("s3b_1_fft", "NAME = \"s3b_1_fft\"\n#{check}")
app("s3b_2_verify", "NAME = \"s3b_2_verify\"\n#{check}", "native = \"verify\"\n")

# Never returns: only a forced end (fmrb_app_kill) stops it
app("s3b_loop", <<~'RUBY')
  class Endless
    # @native
    #: () -> int32
    def turn
      i = 0
      while true
        i = (i + 1) & 0xFFFF
      end
      i
    end
  end

  class S3bLoop < FmrbApp
    def on_update
      puts "S3CHECK loop: begins"
      Endless.new.turn
      1000
    end
  end
RUBY

# One marked method whose compile takes more memory than it may have (long
# before the mruby of it is large); its answer must be right all the same
lines = (1..800).map { |i| "    a = (a * #{i % 7 + 2} + #{i}) & 0xFFFF" }
want = (1..800).inject(3) { |a, i| (a * (i % 7 + 2) + i) & 0xFFFF }
long = "class Long\n  # @native\n  #: (int32) -> int32\n  def m(a)\n#{lines.join("\n")}\n    a\n  end\nend\n"
app("s3b_3_long", long + <<~RUBY + FINISH.gsub(/^/, "  ") + "end\n")
  class S3bLong < FmrbApp
    def say(s)
      puts "S3CHECK \#{s}"
      @text = (@text || "") + s + "\\n"
    end

    def on_update
      n = Long.new.m(3)
      say "long: \#{n == #{want} ? "right" : "WRONG \#{n}"}, native \#{Object.const_defined?(:PicoAOT) ? PicoAOT.stats.size : 0}"
      finish("s3b_3_long")
      1000
    end
RUBY

ARGV.each { |d| Dir["#{d}/*.app.{rb,toml}"].each { |f| FileUtils.cp(f, OUT) } }
names = Dir["#{OUT}/*.app.rb"].map { |f| File.basename(f, ".app.rb") }.reject { |n| n == "s3b_loop" }.sort_by { |n| [n.start_with?("s3b_") ? 0 : 1, n] }

File.write("#{OUT}/s3b.app.rb", <<~RUBY)
  class S3bStart < FmrbApp
    STEPS = #{names.inspect}

    def on_create
      @i = -1
      @name = nil
      @free = 0
      puts "S3CHECK start"
    end

    def pid_of(name)
      p = FmrbApp.ps.find { |x| x[:name].to_s.include?(name) }
      p && p[:id]
    end

    def on_update
      now = Machine.uptime_us / 1000
      if @name
        pid = pid_of(@name)
        @seen = true if pid
        return 50 if pid || (!@seen && now - @t < 15000)
        puts "S3CHECK gone \#{@name} after \#{now - @t} ms\#{@seen ? "" : ", it never came up"}"
        @name = nil
        return 1500
      end
      @i += 1
      if @i < STEPS.size
        @name = STEPS[@i]
        @seen = false
        @t = now
        puts "S3CHECK start \#{@name}"
        send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL, { "cmd" => "spawn", "app_name" => "#{HOME}/\#{@name}.app.rb" })
        return 50
      end
      puts "S3CHECK all done" if @i == STEPS.size
      1000
    end
  end
RUBY
File.write("#{OUT}/s3b.app.toml", "app_screen_name = \"S3B\"\ndefault_window_mode = \"window\"\ndefault_window_width = 100\ndefault_window_height = 40\n")
puts "#{OUT}: #{names.join(", ")}", "startup_app = \"#{HOME}/s3b.app.rb\""
