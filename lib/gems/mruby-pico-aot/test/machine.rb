# The machine code paotc makes for the P4 (--rv32) and the S3 (--xtensa), run
# on the PC by qemu-riscv32-static and by the qemu-system-xtensa of the ESP-IDF
# image. The program that runs
# it (board_run.c, driver.c) and the instructions to compare with (rv32_asm.c,
# xtensa_asm.c) need the ESP-IDF toolchain once: its gcc on PATH, or docker and
# PAOT_IMAGE as for tools/paotblob.
class MachineCode
  BLOB = "-std=gnu11 -O2 -Wall -Wextra -Werror -ffp-contract=off -fno-math-errno".freeze    # as tools/paotblob
  attr_reader :name, :board, :run, :flags, :gcc, :option, :link

  # asm: options of as for the list; before: its first lines; list: which part of
  # the object is compared
  def initialize(name, board, option:, tool:, flags:, asm:, before:, link:)
    @name, @board, @option, @tool, @flags, @asm, @before, @link = name, board, option, tool, flags, asm, before, link
    @gcc = "#{tool}gcc"
    @run = "#{Harness::WORK}/#{name}"
    @tally = Hash.new(0)
    @no = 0
  end

  def missing
    return no_qemu if no_qemu
    return if system("command -v #{@gcc} > /dev/null") || image?
    "no #{@gcc}, and no PAOT_IMAGE here to run it in"
  end

  def image? = ENV["PAOT_IMAGE"] && system("docker image inspect #{ENV["PAOT_IMAGE"]} > /dev/null 2>&1")

  def tools(script)
    File.write("#{@run}/build.sh", "set -e\n#{script}")
    return Harness.sh("sh", "#{@run}/build.sh") if system("command -v #{@gcc} > /dev/null")
    Harness.sh("docker", "run", "--rm", "-u", "#{Process.uid}:#{Process.gid}", "-e", "HOME=/tmp", "-v", "#{@run}:/work", "-w", "/work",
               "--entrypoint", "bash", ENV["PAOT_IMAGE"], "-c", ". $IDF_PATH/export.sh > /dev/null 2>&1; sh build.sh")
  end

  # False when it cannot run here; says why once
  def ready?
    return @ready unless @ready.nil?
    if (why = missing)
      puts "#{@name}: skipped, #{why}"
      return @ready = false
    end
    FileUtils.mkdir_p(run)
    ins = (%w[test/board_run.c test/driver.c test/board_xtensa.S test/board_xtensa.ld] + ["test/#{@name}_asm.c", "include/paot_rt.h", "compiler/paot_#{@name}_asm.h"]).map { |f| "#{Harness::GEM}/#{f}" }
    outs = %w[run.exe asm.bin].map { |f| "#{@run}/#{f}" }
    unless outs.all? { |o| File.exist?(o) && ins.all? { |i| File.mtime(i) <= File.mtime(o) } }
      FileUtils.cp(ins, run)
      Harness.sh(PaotBuild::CC, *Harness::WARN, "-I#{Harness::GEM}/compiler", "#{run}/#{@name}_asm.c", "-o", "#{@run}/asm.exe")
      list = Harness.sh("#{@run}/asm.exe")
      File.write("#{@run}/asm.txt", list)
      File.write("#{@run}/asm.s", @before + list.lines.map { |l| l[/\A[^;]*/] }.join("\n") + "\n#{".end no-transform\n" if @before.include?("no-transform")}")
      gcc = "#{@gcc} #{@flags} -std=gnu11 -O2"
      tools(<<~SH)
        #{@tool}as #{@asm} -o asm.o asm.s
        #{@tool}objcopy -O binary -j .text asm.o asm.bin
        #{gcc} -Wall -Wextra -Werror -Wno-prio-ctor-dtor -DPAOT_DRIVER_IMAGE #{@link} board_run.c driver.c -lm -o run.exe
      SH
    end
    @ready = true
  end

  # The compiler runs on the board, on the stack of a task: no frame of it
  # made by the board's gcc may be large
  def frames
    return unless ready?
    dir = "#{@run}/frames"
    own = Dir["#{Harness::GEM}/{compiler,include}/*.[ch]"]
    return if File.exist?("#{dir}/ok") && own.all? { |f| File.mtime(f) <= File.mtime("#{dir}/ok") }
    FileUtils.rm_rf(dir)
    FileUtils.mkdir_p("#{dir}/inc")
    PaotBuild.includes.reverse_each { |i| FileUtils.cp_r("#{i[2..]}/.", "#{dir}/inc") unless i[2..].start_with?(Harness::GEM) }
    FileUtils.cp(own, dir)
    list = tools("cd frames; ls *.c | xargs -P 8 -I{} #{@gcc} #{@flags} -std=gnu11 -Os -fstack-usage -I. -Iinc -c {}; cat *.su\n")
    big = list.lines.select { |l| l.split("\t")[1].to_i > 256 }
    check(list.lines.size > 100 && big.empty?, "frames of at most 256 bytes, made by the #{@board}'s gcc", big.join)
    puts "#{@name}: the compiler's largest frame is #{list.lines.map { |l| l.split("\t")[1].to_i }.max} bytes (#{list.lines.size} functions)"
    File.write("#{dir}/ok", "") if big.empty?
  end

  def encodings
    have = File.readlines("#{@run}/asm.txt", chomp: true)
    bytes = File.binread("#{@run}/asm.bin")
    want = have.map { |l| (bytes.slice!(0, l[/\h+\z/].size / 2) || "").ljust(4, "\0").unpack1("V") }
    want << 0 unless bytes.delete("\0").empty?
    check(want.size == have.size, "#{@name}: as made #{want.size} instructions of #{have.size}")
    bad = have.zip(want).reject { |h, w| h[/\h+\z/].hex == w }
    check(bad.empty?, "#{@name}: #{bad.size} instructions are not what as makes", bad.map { |h, w| format("%s, as: %08x", h, w || 0) }.join("\n"))
    puts "#{@name}: #{have.size} encodings, the same as as makes"
  end

  # The same cases by the machine code: each gives what the C version gave.
  # Then without the optimization, with three registers and all branches long
  def compare(name, cases, c)
    return unless ready?
    once(name, cases, c)
    once(name, cases, c, "--no-opt")
    once(name, cases, c, "--few-regs", "--far")
  end

  # The C version made for the board too, by gcc: with it NaNs are compared by
  # their bits. Not on the S3: its CPU hands on one of two NaNs, and gcc may
  # turn a sum round
  def c_version(name, cases)
    FileUtils.cp("#{Harness::WORK}/#{name}.c", "#{@run}/#{name}.c")
    tools("#{@gcc} #{@flags} #{BLOB} -Wno-prio-ctor-dtor #{@link} board_run.c driver.c #{name}.c -lm -o #{name}.exe\n")
    File.write("#{@run}/#{name}.cases", Harness.driver_text(cases))
    Harness.outcomes(Harness.sh(*command("#{@run}/#{name}.exe", "#{@run}/#{name}.cases", *("bits" if same_nan?))))
  end

  def once(name, cases, c, *options)
    bits = options.delete("bits")
    rb = "#{Harness::WORK}/#{name}.rb"
    img = "#{@run}/#{name}#{options.join}.img"
    notes, st = Open3.capture2e(PaotBuild.paotc, rb, @option, "-o", img, *options)
    abort "paotc #{@option}: #{notes}" unless [0, 1].include?(st.exitstatus)
    refused = notes.scan(/: (\w+)#(\w+): (.*)/).to_h { |k, m, why| [[k, m], why] }
    refused = refused.slice(*cases.map { |k| [k.cls, k.meth] })     # not what the C version refuses too
    refused.each { |m, why| check(why.include?("too much stack"), "#{@name} #{name}#{options.join(" ")}: #{m.join("#")} is refused", why) }
    @no += refused.size
    File.write("#{img}.cases", Harness.driver_text(cases.reject { |k| refused[[k.cls, k.meth]] }))
    out, err, st = Open3.capture3(*command("#{@run}/run.exe", "#{img}.cases", img, *bits))
    got = Harness.outcomes(out)
    check(st.success?, "#{@name} #{name}: the program ended with #{st}", "#{err}\nafter case #{got.keys.last}")
    bad = cases.reject { |k| refused[[k.cls, k.meth]] || got[k.id] == c[k.id] }
    no = cases.count { |k| refused[[k.cls, k.meth]] }
    @tally[:calls] += cases.size - no - bad.size
    @tally[:refused] += no
    bad.first(3).each { |k| check(false, "#{@name} #{name}#{options.join(" ")} #{k.id} #{k.meth}(#{k.args.inspect[0, 200]}) #{k.iv.inspect[0, 300]}", "C:    #{c[k.id].to_s[0, 300]}\n#{@name}: #{got[k.id].to_s[0, 300]}") }
    $failed += [bad.size - 3, 0].max
  end

  # Every pair of edge values through what the other tests seldom reach: long
  # divisions, shifts by a variable, products of unsigned numbers, int64 moves
  WORDS = [0, 1, -1, 2, -2, 3, 7, -7, 10, 1000, 65535, 65536, 2**31 - 1, 2**31, -2**31, -2**31 - 1, 2**32 - 1, 2**32, -2**32,
           2**32 + 1, 2**33 + 5, 10**12 + 7, -10**12 - 7, 2**52 + 3, 2**62, 2**63 - 1, -2**63, -2**63 + 1].freeze
  OPS = {
    "a / b" => 0, "a % b" => 0, "a / (b << 20 | 1)" => 0, "a % (b << 20 | 1)" => 0, "a / (-b - 2)" => 0, "a % (-b - 2)" => 0,
    "a / (-(b << 20) - 2)" => 0, "a % (-(b << 20) - 2)" => 0, "a / 7" => 0, "a % 7" => 0, "a / -7" => 0, "a % -7" => 0,
    "a / 5_000_000_000" => 0, "a % -5_000_000_000" => 0, "a / 1024" => 0, "a % 1024" => 0, "a % 1_099_511_627_776" => 0,
    "a >> (b & 63)" => 0, "c << (b & 31)" => 0, "a & 1023 << (b & 31)" => 0, "a >> 0" => 0, "a >> 1" => 0, "a >> 31" => 0,
    "a >> 32" => 0, "a >> 33" => 0, "a >> 63" => 0, "c << 0" => 0, "c << 1" => 0, "c << 31" => 0, "c << 32" => 0, "b << 5" => 0,
    "b * c" => 0, "c * c" => 0, "c * 65_536" => 0, "c * -3" => 0, "b * 3" => 0, "(a & 255) * (b & 255)" => 0, "~a" => 0,
    "a ^ b" => 0, "a | c" => 0, "a & c" => 0, "a & -4_294_967_296" => 0, "(a >> 1).abs" => 0, "(a >> 1) + (c << 3)" => 0,
    "(a >> 2) - b" => 0, "b - (a >> 2)" => 0, "c.abs + b" => 0, "a + b" => 0, "a - c" => 0, "c + c * 2" => 0,
    # with a check for more than 64 bits. 2: only compared with C, Ruby's
    # numbers go on beyond 64 bits (or its shifts take all memory)
    "a * a" => 0, "a * b" => 0, "a * c" => 0, "a * 3" => 0, "a * -1" => 0, "a * 4_294_967_297" => 0, "a * -5_000_000_000" => 0, "a / c" => 0, "a / -1" => 0,
    "(a / c) % 7" => 2, "a << 1" => 0, "a << 31" => 0, "a << 40" => 0, "a << (c & 127) - 63" => 0, "a >> (c & 127) - 63" => 0, "b << (c & 127) - 63" => 0,
    "c << (a & 127) - 63" => 0, "c >> (a & 127) - 63" => 0, "a >> a % 70" => 0, "a >> c" => 2, "a << c" => 2, "a >> b" => 2, "c << a" => 2, "c >> a" => 2
  }.freeze

  def grid
    return unless ready?
    src = +"class G\n"
    OPS.each_key.with_index { |e, i| src << "  # @native\n  #: (int64, uint32, int32) -> int64\n  def m#{i}(a, b, c)\n    #{e}\n  end\n" }
    %w[< <= > >= == !=].each_with_index do |op, i|
      src << "  # @native\n  #: (int64, uint32, int32) -> int32\n  def c#{i}(a, b, c)\n    r = 0\n    r += 1 if a #{op} b\n    r += 2 if b #{op} a\n" \
             "    r += 4 if a #{op} c\n    r += 8 if b #{op} c\n    t = a #{op} b\n    r += 16 if t || c == 5\n    r\n  end\n"
    end
    src << "  # @native\n  #: (int64, uint32, int32) -> int64\n  def turn(a, b, c)\n    x = a\n    y = 5 #: int64\n    z = -a / 3 #: int64\n    i = 0\n" \
           "    while i < (b & 7)\n      t = x\n      x = y\n      y = z\n      z = t\n      i += 1\n    end\n    (x >> 2) + (y >> 3) - (z >> 4)\n  end\n" \
           "  # @native\n  #: (Array[int32]) -> int32\n  def near(v)\n    s = 0\n    i = -3 #: int64\n    while i < 2\n      s ^= v[i + 3]\n      i += 1\n" \
           "    end\n    s\n  end\nend\n"
    notes = Harness.compile("grid", src)
    cases = []
    (OPS.keys.each_with_index.map { |_, i| "m#{i}" } + 6.times.map { |i| "c#{i}" } + ["turn"]).each do |m|
      next if notes.any? { |n| n.include?("G##{m}:") }
      small = WORDS.select { |c| c.between?(-2**31, 2**31 - 1) }
      WORDS.each do |a|
        [0, 1, 7, 65536, 2**31, 2**32 - 1].each_with_index do |b, k|
          cases << Harness::Case.new(id: "#{m}_#{cases.size}", cls: "G", meth: m, args: [a, b, small[(cases.size + k) % small.size]], iv: {}, void: false)
        end
      end
    end
    [nil, 7, 2**31].each { |x| 5.times { |k| cases << Harness::Case.new(id: "near_#{cases.size}", cls: "G", meth: "near", args: [Array.new(5) { |j| j == k ? x : j }], iv: {}, void: false) } }
    c = Harness.run_c("grid", cases)
    r = cases.reject { |k| k.meth.start_with?("m") && OPS.values[k.meth[1..].to_i] == 2 }.each_slice(1500).map { |l| Harness.run_ruby("grid", src, l, :cruby) }.inject(:merge)
    cases.each { |k| check(c[k.id] == r[k.id], "grid #{k.id} #{k.args}: C and CRuby", "C: #{c[k.id]}\nRuby: #{r[k.id]}\n#{OPS.keys[k.meth[1..].to_i]}") if r[k.id] && (c[k.id].start_with?("ok") || (k.meth.start_with?("m") && r[k.id] =~ /\Aok i(-?\d+)/ && $1.to_i.between?(-2**63, 2**63 - 1))) }
    before = @tally[:calls]
    compare("grid", cases, c)
    puts "#{@name}: #{@tally[:calls] - before} calls with edge values; not made here: #{notes.size} of C, #{notes.first(3)}"
  end

  # Too much stack is refused, and with it what calls the method
  def deep
    return unless ready?
    n = 300
    list = (0...n).map { |k| "v#{k}" }
    File.write("#{@run}/deep.rb", "class D\n  # @native\n  #: (int32) -> int32\n  def big(x)\n" + list.map.with_index { |v, k| "    #{v} = x ^ #{k + 1}\n" }.join +
               "    s = 0\n    while s < x\n" + list.map { |v| "      s ^= #{v}\n" }.join + "    end\n    s\n  end\n" \
               "  # @native\n  #: (int32) -> int32\n  def calls(x)\n    big(x) + 1\n  end\n  # @native\n  #: (int32) -> int32\n  def small(x)\n    x + 1\n  end\nend\n")
    out, = Open3.capture2e(PaotBuild.paotc, "#{@run}/deep.rb", @option, "--sizes", "-o", "#{@run}/deep.img")
    check(out =~ /D#big: it needs too much stack/ && out =~ /D#calls: it calls big, which was refused/ && out =~ /D#small: \d+ bytes/, "#{@name}: too much stack", out)
  end

  # float32: every pair of these through every operation, against gcc's code
  # for the board, to the last bit
  FLOATS = [0.0, -0.0, 1.0, -1.0, 0.1, -2.75, 1.5, 3.0, 8_388_609.0, 16_777_217.0, 2.0**31, -2.0**31, 2.0**31 - 128, -2.0**31 - 256, 2.0**32,
            2.0**63, 2.0**63 - 2.0**39, -2.0**63, -2.0**63 - 2.0**40, 3.4028234663852886e+38, 3.4028235677973366e+38, 1.0e39, 2.0**-126, 1.0e-40,
            2.0**-149, 2.0**-150, 1 + 2.0**-24, 1 + 2.0**-24 + 2.0**-52, 1 + 3 * 2.0**-24, Float::INFINITY, -Float::INFINITY].map { |v| Harness::Bits.new([v].pack("G").unpack1("Q>")) }
           .push(*[0x7ff8000000000000, 0xfff8000000000000, 0x7ff0000000000001, 0xfff4000020000000].map { |n| Harness::Bits.new(n) }).freeze
  FOPS = ["a + b", "a - b", "a * b", "a / b", "a % b", "-a - b", "a.abs * b", "a * b + a", "a - b * 0.1", "2.5 - a / b", "a % 3.0", "-7.25 % b", "a < b ? a : b",
          "a >= b ? a : -b", "Math.sqrt(a) + b", "Math.sqrt(a.abs)", "0.0 * a", "a + 1", "@g[0]", "@k + a"].freeze
  FTESTS = ["a < b", "a <= b", "a > b", "a >= b", "a == b", "a != b", "!(a < b)", "a != 0.0"].freeze
  WHOLE = [0, 1, -1, 2**24 + 1, 2**25 + 3, -2**24 - 1, 2**31 - 1, -2**31, 2**31, 2**32 - 1, 2**32 + 1, 2**53 + 1, 2**62 + 2**38 + 1, 2**63 - 1, -2**63, -2**40 - 2**16 - 1].freeze

  def floats
    return unless ready?
    src = +"class X\n  # @rbs @g: Array[float32]\n  # @rbs @k: float32\n  # @rbs @n: int32\n  C = [0.5, -0.0, 3, 1.0e-40]\n"
    one = ->(name, sig, body) { src << "  # @native\n  #: #{sig}\n  def #{name}\n#{body.gsub(/^/, "    ")}\n  end\n" }
    FOPS.each_with_index { |e, i| one.call("o#{i}(a, b)", "(float32, float32) -> float32", e) }
    FTESTS.each_with_index do |e, i|
      one.call("t#{i}(a, b)", "(float32, float32) -> int32", "r = 0\nr += 1 if #{e}\nr += 2 unless #{e}\nt = #{e}\nr += 4 if t\nr += 8 while r < 8 && (#{e})\nr")
    end
    one.call("to32(a, b)", "(float32, float32) -> int32", "x = a.to_i\nx")
    one.call("to64(a, b)", "(float32, float32) -> int64", "a.to_i")
    one.call("tou(a, b)", "(float32, float32) -> void", "u = a.to_i #: uint32\n@n = u & 0xffff")
    one.call("keep(a, b)", "(float32, float32) -> void", "@g[1] = a * b\n@g[2] = a\n@g[3] = 0.1\n@g[4] = @g[0]\n@k = b")
    one.call("of(v, u, i)", "(int64, uint32, int32) -> float32", "@g[1] = v\n@g[2] = u\n@g[3] = i.to_f / 3\n@k = v\nv.to_f + u + i")
    one.call("sum(a, b)", "(float32, float32) -> float32",
             "s = 0.0\nk = 1.5\ni = 0\nwhile i < @g.size\n  s = s * 0.5 + @g[i] * C[i & 3]\n  k += i / 3.0\n  @g[i] = (s + k) % 7.0\n  i += 1\nend\ns + k * a - b")
    # Every register for float32 is in use where a function may be called
    names = Array.new(22) { |k| "c#{k}" }
    one.call("crowd(a, b, v)", "(float32, float32, int64) -> float32", names.map.with_index { |n, i| "#{n} = a * #{i + 1.5}" }.join("\n") +
             "\nf = v.to_f\ni = (a * b).to_i #: int64\nr = f * a + i\n" + names.map { |n| "r = r * 0.5 + #{n}" }.join("\n") + "\nr")
    src << "end\n"
    notes = Harness.compile("floats", src)
    check(notes.empty?, "#{@name}: the float32 methods are compiled", notes.join("\n"))
    cases = []
    add = lambda do |m, args, g = [1.5, 2, 3.0, 4.0, 5.0]|
      cases << Harness::Case.new(id: "#{m}_#{cases.size}", cls: "X", meth: m, args: args, iv: { "@g" => g.dup, "@k" => 0.25, "@n" => 1 }, void: false)
    end
    names = FOPS.each_index.map { |i| "o#{i}" } + FTESTS.each_index.map { |i| "t#{i}" }
    names.each { |m| FLOATS.each_with_index { |a, i| FLOATS.each_with_index { |b, j| add.call(m, [a, b]) if (i + j) % 3 == 0 || [i, j].min < 2 || i == j || j > 28 } } }
    %w[to32 to64 tou keep].each { |m| FLOATS.each { |a| add.call(m, [a, FLOATS[2]], [a, 1, 2, 3, 4]) } }
    WHOLE.each { |v| add.call("of", [v, v & 0xffffffff, (v & 0xffffffff) - 2**31]) }
    WHOLE.each { |v| add.call("crowd", [1.25, 3.0e9, v]) }
    WHOLE.each { |v| add.call("o18", [1.0, 2.0], [v]) }
    [nil, true, 2**40].each { |v| 3.times { |k| add.call("sum", [1.5, 2.0], [0.5, 3, 7.0, k == 0 ? v : 9, k == 1 ? v : -2.5, k == 2 ? v : 1.0e30]) } }
    c = c_version("floats", cases)
    [[], ["--no-opt"], ["--few-regs", "--far"]].each { |o| once("floats", cases, c, *o, *("bits" if same_nan?)) }
    puts "#{@name}: #{cases.size} calls of float32 methods, the same to the last bit as gcc's code (#{c.values.count { |v| v.start_with?("ok fnan") }} give NaN)"
  end

  def report
    return unless @ready
    puts "#{@name}: #{@tally[:calls]} calls the same in machine code, #{@tally[:refused]} not (#{@no} methods need too much stack)"
  end
end

class Rv32Code < MachineCode
  QEMU = ENV["PAOT_QEMU"] || "qemu-riscv32-static"
  def same_nan? = true
  def no_qemu = system("command -v #{QEMU} > /dev/null 2>&1") ? nil : "no #{QEMU}"
  def command(exe, *args) = ["timeout", "100", QEMU, exe, *args]
end

# qemu's user mode has no CPU with all the S3's has (muluh and the float32
# unit). Its system mode has the S3's own; we use it without an operating
# system, on the machine "sim". The qemu that knows it comes with ESP-IDF.
class XtensaCode < MachineCode
  QEMU = "qemu-system-xtensa".freeze
  def here? = @here.nil? ? @here = system("#{QEMU} -cpu help 2> /dev/null | grep -q esp32s3") : @here
  def same_nan? = false
  def no_qemu = here? || image? ? nil : "no #{QEMU} with the CPU esp32s3, and no PAOT_IMAGE that has it"

  def command(exe, *args)
    list = ["timeout", "100", QEMU, "-M", "sim", "-cpu", "esp32s3", "-m", "64M", "-nographic", "-monitor", "none", "-serial", "none",
            "-semihosting-config", ["enable=on", *[exe, *args].map { |a| "arg=#{a}" }].join(","), "-kernel", exe]
    return list if here?
    ["docker", "run", "--rm", "-u", "#{Process.uid}:#{Process.gid}", "-v", "#{PaotBuild::DIR}:#{PaotBuild::DIR}", "-v", "#{Harness::GEM}:#{Harness::GEM}:ro", "--entrypoint", "bash", ENV["PAOT_IMAGE"],
     "-c", "PATH=$(echo /opt/esp/tools/qemu-xtensa/*/qemu/bin):$PATH; exec \"$@\"", "sh", *list]
  end
end

Rv32 = Rv32Code.new("rv32", "P4", option: "--rv32", tool: "riscv32-esp-elf-", flags: "-march=rv32imafc_zicsr_zifencei -mabi=ilp32f",
                    asm: "-march=rv32imafc_zicsr_zifencei", before: ".option norvc\n.option norelax\n", link: "-nostartfiles -static -Wl,-e,_start")
Xtensa = XtensaCode.new("xtensa", "S3", option: "--xtensa", tool: "xtensa-esp32s3-elf-", flags: "", asm: "", before: ".begin no-transform\n",
                        link: "-nostartfiles -static -Wl,-T,board_xtensa.ld board_xtensa.S")
MACHINES = [Rv32, Xtensa].freeze

def machine(m)
  return unless m.ready?
  m.encodings
  m.frames
  m.grid
  m.deep
  m.floats
end

def rv32 = machine(Rv32)
def xtensa = machine(Xtensa)
