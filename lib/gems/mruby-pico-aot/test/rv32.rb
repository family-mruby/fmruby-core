# The P4 machine code of paotc --rv32, run on the PC by qemu-riscv32-static.
# The program that runs it (rv32_run.c, driver.c) and the instructions to
# compare with (rv32_asm.c) need the ESP-IDF toolchain once: riscv32-esp-elf-gcc
# on PATH, or docker and PAOT_IMAGE as for tools/paotblob.
module Rv32
  QEMU = ENV["PAOT_QEMU"] || "qemu-riscv32-static"
  RUN = "#{Harness::WORK}/rv32"
  FLAGS = "-march=rv32imafc_zicsr_zifencei -mabi=ilp32f".freeze
  @tally = Hash.new(0)
  @why = Hash.new(0)

  module_function

  def missing
    return "no #{QEMU}" unless system("command -v #{QEMU} > /dev/null 2>&1")
    return if system("command -v riscv32-esp-elf-gcc > /dev/null") || (ENV["PAOT_IMAGE"] && system("docker image inspect #{ENV["PAOT_IMAGE"]} > /dev/null 2>&1"))
    "no riscv32-esp-elf-gcc, and no PAOT_IMAGE here to run it in"
  end

  def tools(script)
    File.write("#{RUN}/build.sh", "set -e\n#{script}")
    return Harness.sh("sh", "#{RUN}/build.sh") if system("command -v riscv32-esp-elf-gcc > /dev/null")
    Harness.sh("docker", "run", "--rm", "-u", "#{Process.uid}:#{Process.gid}", "-e", "HOME=/tmp", "-v", "#{RUN}:/work", "-w", "/work",
               "--entrypoint", "bash", ENV["PAOT_IMAGE"], "-c", ". $IDF_PATH/export.sh > /dev/null 2>&1; sh build.sh")
  end

  # False when it cannot run here; says why once
  def ready?
    return @ready unless @ready.nil?
    if (why = missing)
      puts "rv32: skipped, #{why}"
      return @ready = false
    end
    FileUtils.mkdir_p(RUN)
    ins = %w[test/rv32_run.c test/driver.c test/rv32_asm.c include/paot_rt.h compiler/paot_rv32_asm.h].map { |f| "#{Harness::GEM}/#{f}" }
    outs = %w[run.exe asm.bin].map { |f| "#{RUN}/#{f}" }
    unless outs.all? { |o| File.exist?(o) && ins.all? { |i| File.mtime(i) <= File.mtime(o) } }
      FileUtils.cp(ins, RUN)
      Harness.sh(PaotBuild::CC, *Harness::WARN, "-I#{Harness::GEM}/compiler", ins[2], "-o", "#{RUN}/asm.exe")
      list = Harness.sh("#{RUN}/asm.exe")
      File.write("#{RUN}/asm.txt", list)
      File.write("#{RUN}/asm.s", ".option norvc\n.option norelax\n" + list.lines.map { |l| l[/\A[^;]*/] }.join("\n") + "\n")
      gcc = "riscv32-esp-elf-gcc #{FLAGS} -std=gnu11 -O2"
      tools(<<~SH)
        riscv32-esp-elf-as -march=rv32im -o asm.o asm.s
        riscv32-esp-elf-objcopy -O binary -j .text asm.o asm.bin
        #{gcc} -Wall -Wextra -Werror -Wno-prio-ctor-dtor -DPAOT_DRIVER_IMAGE -nostartfiles -static -Wl,-e,_start rv32_run.c driver.c -lm -o run.exe
      SH
    end
    @ready = true
  end

  def encodings
    want = File.binread("#{RUN}/asm.bin").unpack("V*")
    have = File.readlines("#{RUN}/asm.txt", chomp: true)
    check(want.size == have.size, "rv32: as made #{want.size} instructions of #{have.size}")
    bad = have.zip(want).reject { |h, w| h[/\h+\z/].hex == w }
    check(bad.empty?, "rv32: #{bad.size} instructions are not what as makes", bad.map { |h, w| format("%s, as: %08x", h, w || 0) }.join("\n"))
    puts "rv32: #{have.size} encodings, the same as as makes"
  end

  # The same cases by the machine code: each gives what the C version gave.
  # Then without the optimization, with three registers and all branches long
  def compare(name, cases, c)
    return unless ready?
    once(name, cases, c)
    once(name, cases, c, "--no-opt")
    once(name, cases, c, "--few-regs", "--far")
  end

  def once(name, cases, c, *options)
    rb = "#{Harness::WORK}/#{name}.rb"
    img = "#{Harness::WORK}/#{name}#{options.join}.img"
    notes, st = Open3.capture2e(PaotBuild.paotc, rb, "--rv32", "-o", img, *options)
    abort "paotc --rv32: #{notes}" unless [0, 1].include?(st.exitstatus)
    refused = notes.scan(/: (\w+)#(\w+): (.*)/).to_h { |k, m, why| [[k, m], why] }
    refused.each_value { |why| @why[why] += 1 }
    File.write("#{img}.cases", Harness.driver_text(cases.reject { |k| refused[[k.cls, k.meth]] }))
    out, err, st = Open3.capture3("timeout", "60", QEMU, "#{RUN}/run.exe", "#{img}.cases", img)
    got = Harness.outcomes(out)
    check(st.success?, "rv32 #{name}: the program ended with #{st}", "#{err}\nafter case #{got.keys.last}")
    bad = cases.reject { |k| refused[[k.cls, k.meth]] || got[k.id] == c[k.id] }
    no = cases.count { |k| refused[[k.cls, k.meth]] }
    @tally[:calls] += cases.size - no - bad.size
    @tally[:refused] += no
    bad.first(3).each { |k| check(false, "rv32 #{name}#{options.join(" ")} #{k.id} #{k.meth}(#{k.args.inspect[0, 200]}) #{k.iv.inspect[0, 300]}", "C:    #{c[k.id].to_s[0, 300]}\nrv32: #{got[k.id].to_s[0, 300]}") }
    $failed += [bad.size - 3, 0].max
  end

  # Every pair of edge values through what the other tests seldom reach: long
  # divisions, shifts by a variable, products of unsigned numbers, int64 moves
  WORDS = [0, 1, -1, 2, -2, 3, 7, -7, 10, 1000, 65535, 65536, 2**31 - 1, 2**31, -2**31, -2**31 - 1, 2**32 - 1, 2**32, -2**32,
           2**32 + 1, 2**33 + 5, 10**12 + 7, -10**12 - 7, 2**52 + 3, 2**62, 2**63 - 1, -2**63, -2**63 + 1].freeze
  OPS = {
    "a / b" => 1, "a % b" => 1, "a / (b << 20 | 1)" => 0, "a % (b << 20 | 1)" => 0, "a / (-b - 2)" => 0, "a % (-b - 2)" => 0,
    "a / (-(b << 20) - 2)" => 0, "a % (-(b << 20) - 2)" => 0, "a / 7" => 0, "a % 7" => 0, "a / -7" => 0, "a % -7" => 0,
    "a / 5_000_000_000" => 0, "a % -5_000_000_000" => 0, "a / 1024" => 0, "a % 1024" => 0, "a % 1_099_511_627_776" => 0,
    "a >> (b & 63)" => 0, "c << (b & 31)" => 0, "a & 1023 << (b & 31)" => 0, "a >> 0" => 0, "a >> 1" => 0, "a >> 31" => 0,
    "a >> 32" => 0, "a >> 33" => 0, "a >> 63" => 0, "c << 0" => 0, "c << 1" => 0, "c << 31" => 0, "c << 32" => 0, "b << 5" => 0,
    "b * c" => 0, "c * c" => 0, "c * 65_536" => 0, "c * -3" => 0, "b * 3" => 0, "(a & 255) * (b & 255)" => 0, "~a" => 0,
    "a ^ b" => 0, "a | c" => 0, "a & c" => 0, "a & -4_294_967_296" => 0, "(a >> 1).abs" => 0, "(a >> 1) + (c << 3)" => 0,
    "(a >> 2) - b" => 0, "b - (a >> 2)" => 0, "c.abs + b" => 0, "a + b" => 0, "a - c" => 0, "c + c * 2" => 0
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
    r = cases.each_slice(1500).map { |l| Harness.run_ruby("grid", src, l, :cruby) }.inject(:merge)
    cases.each { |k| check(c[k.id] == r[k.id], "grid #{k.id} #{k.args}: C and CRuby", "C: #{c[k.id]}\nRuby: #{r[k.id]}\n#{OPS.keys[k.meth[1..].to_i]}") if c[k.id].start_with?("ok") }
    before = @tally[:calls]
    compare("grid", cases, c)
    puts "rv32: #{@tally[:calls] - before} calls with edge values; not made here: #{notes.size} of C, #{notes.first(3)}"
  end

  def report
    return unless @ready
    puts "rv32: #{@tally[:calls]} calls the same in machine code, #{@tally[:refused]} of methods it does not make"
    @why.select { |w, _| w.include?("for this CPU") }.sort_by { |_, n| -n }.each { |w, n| puts "  #{n} methods: #{w}" }
  end
end

def rv32
  return unless Rv32.ready?
  Rv32.encodings
  Rv32.grid
end
