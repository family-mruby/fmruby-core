# resume_test.rb - save the whole machine and go on in another process
# (doc/cloudflare/instruction_e2.md, T4). rake edge:resume runs it.
#
#   ruby edge/tools/resume_test.rb [--reps=N] [--keep=DIR] <core.js>
#
# Every step is a node process of its own (wasm/tools/drive.js --edge): one
# opens things and saves, the next resumes from the file and looks whether
# everything is still there. --keep leaves the images and pictures in DIR.

require "digest"
require "fileutils"
require "json"
require "open3"
require "tmpdir"

ROOT = File.expand_path("../..", __dir__)
DRIVE = File.join(ROOT, "wasm/tools/drive.js")
DAY_MS = 86_400_000
UP = "wait:4000"
ENTER = "key:40"

class ResumeTest
  attr_reader :failures

  def initialize(core, dir)
    @core = core
    @dir = dir
    @failures = []
  end

  def path(name) = File.join(@dir, name)

  # Runs drive.js; the lines it printed itself, and whether it ended well.
  def drive(*commands, flags: [], core: @core)
    out, status = Open3.capture2e("node", DRIVE, "--edge", "--core=#{core}", *flags, *commands)
    out = out.scrub
    @last = out
    [out.lines.grep(/^drive/).map(&:chomp), status.success?]
  end

  def run(*commands, resume: nil, flags: [])
    flags += ["--resume=#{path(resume)}"] if resume
    lines, ok = drive(*commands, flags: flags)
    check("the machine ran to the end of the commands", ok)
    lines
  end

  def check(what, ok)
    puts "#{ok ? 'PASS' : 'FAIL'} #{@scene}: #{what}"
    return if ok
    @failures << "#{@scene}: #{what}"
    File.write(path("failed_#{@failures.size}.log"), @last.to_s)
  end

  def scene(name)
    @scene = name
    yield
  end

  # The values of the hash: and save: lines, in order.
  def states(lines)
    lines.filter_map do |l|
      l =~ /picture=(\h+) body=(\h+) seq=(\d+) ticks=(\d+)/ &&
        { picture: $1, body: $2, seq: $3.to_i, ticks: $4.to_i }
    end
  end

  def file(lines, name)
    line = lines.find { |l| l.start_with?("drive: file #{name} ") } or return nil
    text = line.delete_prefix("drive: file #{name} ")
    text.start_with?('"') ? JSON.parse(text) : nil
  end

  # What every resume has to show: the picture and the tick of the save.
  def same_place(saved, resumed)
    a, b = states(saved).last, states(resumed).first
    check("the first picture is the last one before the save", a && b && a[:picture] == b[:picture])
    check("the tick goes on from the save", a && b && a[:ticks] == b[:ticks])
  end

  def desktop
    scene("desktop") do
      a = run(UP, "save:#{path('boot.img')}", "shot:#{path('desktop_a.png')}")
      b = run("hash:", "wait:2500", "hash:", "launch:default/shell", "wait:2000", "hash:",
              "shot:#{path('desktop_b.png')}", resume: "boot.img")
      same_place(a, b)
      first, later, opened = states(b)
      check("the desktop stays as it was", first && later && first[:body] == later[:body])
      check("an app opens", b.any? { |l| l =~ /launch .* pid=[1-9]/ } && opened && opened[:body] != later[:body])
    end
  end

  def editor
    scene("editor") do
      a = run(UP, "launch:default/editor", "wait:2000", "jtext:a=[1,", "wait:500",
              "save:#{path('editor.img')}", "shot:#{path('editor_a.png')}")
      b = run("hash:", "jtext:2]", "wait:300", "key:22,4", "wait:1000", "jtext:r.txt", "wait:300", ENTER, "wait:1000",
              "file:/home/r.txt", "shot:#{path('editor_b.png')}", resume: "editor.img")
      same_place(a, b)
      check("the unsaved text is there, and what was typed after it", file(b, "/home/r.txt").to_s.strip == "a=[1,2]")
    end
  end

  def game
    scene("game") do
      a = run(UP, "launch:/app/game/breakout/breakout.app.py", "wait:3000", "key:44", "wait:1200",
              "save:#{path('game.img')}", "shot:#{path('game_a.png')}")
      b = run("hash:", "wait:1000", "hash:", "shot:#{path('game_b.png')}", resume: "game.img")
      same_place(a, b)
      first, later = states(b)
      frames = first && later ? later[:seq] - first[:seq] : 0
      check("the game goes on (#{frames} pictures in the next second)", frames >= 20 && first[:body] != later[:body])
    end
  end

  # A local variable, and a file that is open while the machine is away.
  IRB_OPEN = ["launch:default/shell", "wait:2000", "jtext:irb", ENTER, "wait:1500",
              "jtext:a=12345", ENTER, "wait:600",
              'jtext:f=File.open("/home/r.txt","w")', ENTER, "wait:600",
              'jtext:f.write("before ")', ENTER, "wait:600"].freeze
  IRB_CLOSE = ["jtext:foo", ENTER, "wait:600", 'jtext:raise "x"', ENTER, "wait:600",
               "jtext:f.write((a+1).to_s)", ENTER, "wait:600",
               'jtext:f.write(" "+Time.now.to_i.to_s)', ENTER, "wait:600",
               "jtext:f.close", ENTER, "wait:600", "file:/home/r.txt"].freeze

  def irb
    scene("irb") do
      a = run(UP, *IRB_OPEN, "save:#{path('irb.img')}", "shot:#{path('irb_a.png')}")
      b = run("hash:", *IRB_CLOSE, "shot:#{path('irb_b.png')}", resume: "irb.img")
      same_place(a, b)
      irb_written(b, 0)
    end
  end

  def irb_written(lines, ahead_s)
    text = file(lines, "/home/r.txt").to_s
    check("the variable and the open file are there after two exceptions (#{text.inspect})",
          text.start_with?("before 12346 "))
    off = text.split.last.to_i - (Time.now.to_i + ahead_s)
    check("Time.now is the time of the world (#{off} s off)", off.abs <= 30)
  end

  def languages
    scene("lua and python") do
      a = run(UP, "launch:/app/lua/tour.app.lua", "wait:1500", "launch:/app/python/tour.app.py", "wait:2000",
              "save:#{path('languages.img')}", "shot:#{path('languages_a.png')}")
      b = run("hash:", "wait:1000", "hash:", "key:79", "wait:1000", "hash:", "key:20", "wait:1500", "hash:",
              "click:150,430", "shot:#{path('languages_b.png')}", resume: "languages.img")
      same_place(a, b)
      first, later, page, closed = states(b)
      check("both stay as they were", first && later && first[:body] == later[:body])
      check("the Python app turns its page", page && page[:body] != later[:body])
      check("the Python app closes and the Lua one is there", closed && closed[:body] != page[:body])
    end
  end

  # Five times saved and resumed, the last time a day later.
  def many_times
    scene("five times") do
      image = "irb.img"
      5.times do |i|
        ahead = i == 4 ? DAY_MS : 0
        name = "again_#{i + 1}.img"
        lines = run("hash:", "wait:700", "save:#{path(name)}", resume: image, flags: ["--clock-ahead=#{ahead}"])
        first, last = states(lines)
        gone = first && last ? last[:ticks] - first[:ticks] : -1
        check("resume #{i + 1}#{' a day later' if ahead > 0}: #{gone} ticks in 700 ms", gone.between?(500, 1500))
        image = name
      end
      lines = run(*IRB_CLOSE, "shot:#{path('again.png')}", resume: image, flags: ["--clock-ahead=#{DAY_MS}"])
      irb_written(lines, DAY_MS / 1000)
    end
  end

  # The same without a new process: nobody calls pump() for a day.
  def left_alone
    scene("left alone for a day") do
      lines = run(UP, "hash:", "jump:#{DAY_MS}", "wait:700", "hash:")
      first, last = states(lines)
      gone = first && last ? last[:ticks] - first[:ticks] : -1
      check("#{gone} ticks in 700 ms", gone.between?(500, 2500))
      longest = lines.last[/the longest (\d+) ms/, 1].to_i
      check("no long pump (#{longest} ms)", longest.between?(1, 200))
    end
  end

  def stopped_clock
    scene("stopped clock") do
      a = run(UP, "launch:default/editor", "wait:2000", "jtext:abc", "wait:500", "save:#{path('stopped.img')}",
              flags: ["--stop-clock"])
      b = run("hash:", "jtext:def", "wait:500", "hash:", resume: "stopped.img", flags: ["--stop-clock"])
      same_place(a, b)
      first, typed = states(b)
      check("typing goes on", first && typed && first[:body] != typed[:body])
    end
  end

  def refused
    scene("refused") do
      other = path("other")
      FileUtils.mkdir_p(other)
      FileUtils.cp([@core, @core.sub(/\.js\z/, ".wasm")], other)
      File.open(File.join(other, "core.js"), "a") { |f| f.puts }
      system("ruby", File.join(ROOT, "edge/tools/stamp.rb"), "#{other}/core.wasm", "#{other}/core.js",
             out: File::NULL, exception: true)
      refusal("an image of another build", "boot.img", /of another build/, core: "#{other}/core.js")

      bytes = File.binread(path("boot.img"))
      damaged = lambda do |name, wanted, &change|
        copy = bytes.dup
        copy = change.call(copy) || copy
        File.binwrite(path("damaged.img"), copy)
        refusal(name, "damaged.img", wanted)
      end
      flip = ->(b, at) { b.setbyte(at, b.getbyte(at) ^ 1); b }
      damaged.call("a damaged page", /page \d+ is damaged/) { |b| flip.call(b, b.bytesize - 100_000) }
      damaged.call("a damaged header", /header is damaged/) { |b| flip.call(b, 40) }
      damaged.call("a cut off image", /length is wrong/) { |b| b.byteslice(0, b.bytesize - 1) }
      damaged.call("something else", /not an image/) { |_| "hello" * 100 }
    end
  end

  def refusal(what, image, message, core: @core)
    _, ok = drive("hash:", flags: ["--resume=#{path(image)}"], core: core)
    check("#{what} is refused", !ok && @last.match?(message))
  end

  def all
    desktop
    editor
    game
    irb
    languages
    many_times
    left_alone
    stopped_clock
    refused
  end
end

reps = 1
keep = nil
core = nil
ARGV.each do |a|
  case a
  when /\A--reps=(\d+)\z/ then reps = $1.to_i
  when /\A--keep=(.+)\z/ then keep = File.expand_path($1)
  else core = File.expand_path(a)
  end
end
abort "usage: resume_test.rb [--reps=N] [--keep=DIR] <core.js>" unless core && File.exist?(core)

failures = []
reps.times do |i|
  puts "--- run #{i + 1} ---"
  dir = keep || Dir.mktmpdir("edge_resume")
  FileUtils.mkdir_p(dir)
  test = ResumeTest.new(core, dir)
  test.all
  failures += test.failures.map { |f| "run #{i + 1}: #{f}" }
  FileUtils.rm_rf(dir) unless keep || !test.failures.empty?
  puts "logs in #{dir}" if !keep && !test.failures.empty?
end
abort "edge:resume failed:\n  " + failures.join("\n  ") unless failures.empty?
puts "edge:resume: all checks passed in #{reps} run(s)"
