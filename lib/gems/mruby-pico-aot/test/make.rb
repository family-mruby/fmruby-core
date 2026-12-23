# paot_make, what the board calls: the same bytes as the PC's paotc makes,
# within the stack it has there, and nothing left when it is cut short.
module Make
  DIR = "#{Harness::WORK}/make"
  # As libmruby of both boards is built (its build config and mruby-compiler's rake)
  PRISM = "-DPRISM_XALLOCATOR -DPRISM_BUILD_MINIMAL -DPRISM_DEPTH_MAXIMUM=256 -DPM_ARENA_INITIAL_SIZE=2048 " \
          "-DPM_CONSTANT_POOL_MIN_CAPACITY=128 -DNDEBUG".freeze
  STACK = 32 * 1024                    # what a compile gets there
  LEFT = 4 * 1024
  RESERVE = 6 * 1024                   # below it, for when Prism is told to stop

  module_function

  def prism_sources
    gen = "#{PaotBuild::DIR}/prism/src"
    names = Dir["#{PaotBuild::PRISM}/src/*.c"].map { |f| File.basename(f) } | Dir["#{gen}/*.c"].map { |f| File.basename(f) }
    names.map { |n| File.exist?("#{gen}/#{n}") ? "#{gen}/#{n}" : "#{PaotBuild::PRISM}/src/#{n}" }
  end

  def compiler_sources = PaotBuild.sources.reject { |f| f.end_with?("/paot_emit.c") }

  def fresh?(out, ins) = File.exist?(out) && ins.all? { |i| File.mtime(i) <= File.mtime(out) }

  def inputs = [*Dir["#{Harness::GEM}/{compiler,include}/*.[ch]"], "#{__dir__}/make.c", *Dir["#{__dir__}/board_*"], *Dir["#{__dir__}/make/*"], *prism_sources, __FILE__]

  def host
    exe = "#{DIR}/host.exe"
    return exe if fresh?(exe, inputs)
    FileUtils.mkdir_p("#{DIR}/host")
    san = %w[-g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all]
    jobs = prism_sources.map { |c| [c, ["-w", *PRISM.split]] } + [*compiler_sources, "#{__dir__}/make.c"].map { |c| [c, PaotBuild::WARN] }
    jobs = jobs.map do |c, flags|
      o = "#{DIR}/host/#{File.basename(c)}.o"
      [o, inputs, [PaotBuild::CC, "-std=gnu11", *san, *flags, "-I#{__dir__}/make", *PaotBuild.includes, "-c", c, "-o", o]]
    end
    PaotBuild.make(jobs)
    Harness.sh(PaotBuild::CC, *san, *jobs.map(&:first), "-lm", "-lpthread", "-o", exe)
    exe
  end

  # The compiler and Prism as the firmware has them
  def board(m)
    exe = "#{m.run}/make.exe"
    return exe if fresh?(exe, inputs)
    dir = "#{m.run}/make"
    FileUtils.rm_rf(dir)
    %w[prism own inc].each { |d| FileUtils.mkdir_p("#{dir}/#{d}") }
    PaotBuild.includes.reverse_each { |i| FileUtils.cp_r("#{i[2..]}/.", "#{dir}/inc") }
    FileUtils.cp("#{__dir__}/make/prism_xallocator.h", "#{dir}/inc")
    FileUtils.cp(prism_sources, "#{dir}/prism")
    FileUtils.cp([*compiler_sources, "#{__dir__}/make.c"], "#{dir}/own")
    FileUtils.cp(Dir["#{__dir__}/board_*"], dir)
    gcc = "#{m.gcc} #{m.flags} -std=gnu11 -Os -Iinc"
    m.tools(<<~SH)
      cd make
      ls prism/*.c | xargs -P 8 -I{} #{gcc} -w #{PRISM} -c {} -o {}.o
      ls own/*.c | xargs -P 8 -I{} #{gcc} -Wall -Wextra -c {} -o {}.o
      #{gcc} -Wno-prio-ctor-dtor #{m.link} board_run.c prism/*.o own/*.o -lm -o ../make.exe
    SH
    exe
  end

  def show(*cmd)
    out, st = Open3.capture2e("timeout", "100", *cmd)
    [out, st, [out.scan(/^image (\h+)$/).join].pack("H*")]
  end

  # What paotc writes for the same file
  def paotc(rb, m = Rv32)
    img = "#{DIR}/paotc.img"
    _, st = Open3.capture2e(PaotBuild.paotc, rb, m.option, "-o", img)
    [0, 1].include?(st.exitstatus) ? File.binread(img) : ""
  end

  def text(name, source) = "#{DIR}/#{name}.rb".tap { |f| File.write(f, source) }

  # Long chains are deep for the compiler (its limit is 100 nodes) but not for
  # Prism, which takes about 1.6 KB of stack for each nesting of parentheses.
  def deep(name, expr)
    text(name, "class X\n  # @native\n  #: (int32) -> int32\n  def m(a)\n    #{expr}\n  end\nend\n")
  end

  # Nesting Prism stops at the end of the stack, or this compiler at its limit:
  # no overflow, and no method made
  NESTED = {
    "parens" => ["(a + ", "1", ")"], "if" => ["if a > 0\n", "a = 1\n", "end\n"], "while" => ["while a > 9\n", "a -= 1\n", "end\n"],
    "ternary" => ["(a > 0 ? ", "a", " : 1)"], "call" => ["m(", "a", ")"], "minus" => ["-(", "a", ")"], "and" => ["", "a", " && a"]
  }.freeze
  def asks_stack? = File.read("#{PaotBuild::PRISM}/src/prism.c").include?("pm_stack_low")

  def nested(m, exe)
    worst = 0
    NESTED.each do |name, (open, middle, close)|
      [10, 20, 30, 50, 100, 300].each do |n|
        out, st = show(*m.command(exe, deep("nested", "#{open * n}#{middle}#{close * n}"), "show"))
        stack = out[/stack (\d+)/, 1].to_i
        worst = [worst, stack].max
        check(st.success? && out =~ /status [01],/ && (n < 100 || out.include?(", 0 methods")) && stack.between?(1, STACK + RESERVE - 2048),
              "make: #{m.name}: #{name} nested #{n} deep", out[0, 600])
      end
    end
    puts "make: #{m.board}: nested up to 300 deep: the deepest stack is #{worst} bytes of #{STACK + RESERVE}"
  end

  def odd
    {
      "syntax" => ["class X\n  # @native\n  #: () -> void\n  def m(\n", 1, 0],
      "refused" => ["class X\n  # @native\n  #: () -> int32\n  def m\n    puts 1\n    1\n  end\nend\n", 0, 0],
      "none" => ["class X\n  def m = \"@native\"\nend\n", 0, 0],
      "empty" => ["", 0, 0]
    }
  end
end

def make
  FileUtils.mkdir_p(Make::DIR)
  exe = Make.host
  files = Dir["#{__dir__}/subjects/*.rb"].sort + ENV["PAOT_MORE"].to_s.split(":")
  files.each do |rb|
    name = File.basename(rb)
    want = Make.paotc(rb)
    out, st, image = Make.show(exe, rb, "show")
    check(st.success? && image == want && want.size > 100, "make: #{name}, the same as paotc's", out[0, 600])
    step = File.size(rb) > 20_000 ? "37" : "1"
    out, st = Open3.capture2e("timeout", "110", exe, rb, "each", step)
    check(st.success?, "make: #{name}, cut short anywhere", "#{st}\n#{out}")
    puts "make: #{name}: #{out.strip}"
  end
  Make.odd.each do |name, (source, status, methods)|
    out, st = Make.show(exe, Make.text(name, source), "show")
    check(st.success? && out.include?("status #{status}, #{methods} methods") && !out.include?("image"), "make: #{name}", out)
  end
  out, st = Open3.capture2e("timeout", "60", exe, files.first, "take")
  check(st.success?, "make: the pool taken by another task", "#{st}\n#{out}")

  MACHINES.each { |m| make_there(m, files) }
end

# By the board's build of it
def make_there(m, files)
  return puts("make: not with the #{m.board}'s build of it") unless m.ready?
  exe = Make.board(m)
  deep = [Make.deep("chain90", "a#{" + a" * 90}"), Make.deep("chain300", "a#{" + a" * 300}"), Make.deep("parens14", "#{"(a + " * 14}1#{")" * 14}")]
  worst = 0
  (files + deep).each do |rb|
    out, st, image = Make.show(*m.command(exe, rb, "show"))
    name = File.basename(rb)
    check(st.success? && image == (out.include?(", 0 methods") ? "" : Make.paotc(rb, m)), "make: #{name} by the #{m.board}'s build, the same as paotc's", out[0, 600])
    stack = out[/stack (\d+)/, 1].to_i
    worst = [worst, stack].max
    check(stack <= Make::STACK - Make::LEFT, "make: #{name} within the stack", "#{stack} bytes")
    puts "make: #{name}: #{m.board}'s build: #{image.bytesize} bytes, the same; #{out[/peak.*/]}"
  end
  puts "make: #{m.board}: the deepest stack is #{worst} bytes of #{Make::STACK}"
  Make.asks_stack? ? Make.nested(m, exe) : puts("make: this Prism does not ask for the stack, nesting not tried")
end
