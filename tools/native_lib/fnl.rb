#!/usr/bin/env ruby
# Makes a .fnl file, the machine code of a C library for NativeLib
# (doc/native_lib/plan.md, sdk/c/fmrb_nlib.h, components/fmrb_nlib/nlib_image.h).
#
#   ruby tools/native_lib/fnl.rb --cpu esp32p4|esp32s3|x86_64 -o out.fnl
#        [-I DIR] [-D NAME[=VALUE]] [--stack BYTES] [--keep DIR] a.c b.c ...
#
# The ESP32s need ESP-IDF's gcc: on PATH, or in the docker image NLIB_IMAGE (it
# has them behind $IDF_PATH/export.sh). x86_64 is the host's gcc.
#
# The code is linked twice, at two addresses: what differs is an address, and
# goes on the list the loader corrects. Refused, with the names: variables
# (one copy of the code serves every app), and functions that neither the
# library nor nlib_shim.c has.
#
# The stack a call can take is worked out from gcc's call graph and goes into
# the head, for the loader never calls what does not fit. --stack says it
# instead, for a library that recurses.
require "fileutils"
require "open3"
require "tmpdir"

module Fnl
  class Error < StandardError; end

  ROOT = File.expand_path("../..", __dir__)
  HEADER = "#{ROOT}/sdk/c/fmrb_nlib.h"
  # Whole pages, as the loader's memory is: a RISC-V lui then takes the
  # difference as a pointer does. The lowest halfword differs too, which tells
  # where an address begins.
  BASES = [0x40000000, 0x60001000].freeze
  DELTA = BASES[1] - BASES[0]
  COMMON = "-std=gnu11 -O2 -DNDEBUG -ffp-contract=off -fno-math-errno -fno-common -fno-asynchronous-unwind-tables " \
           "-fno-stack-protector -U_FORTIFY_SOURCE -ffunction-sections -fdata-sections -fcallgraph-info=su".freeze
  CPUS = {
    "esp32p4" => { id: 1, ptr: 4, tool: "riscv32-esp-elf-", ld: "", libs: "-lm -lgcc",
                   cc: "-march=rv32imafc_zicsr_zifencei -mabi=ilp32f -mcmodel=medany -msmall-data-limit=0" },
    # No instruction for a square root: newlib's, past the part that sets errno
    "esp32s3" => { id: 2, ptr: 4, tool: "xtensa-esp32s3-elf-", cc: "-mlongcalls",
                   ld: "-Wl,--defsym=sqrtf=__ieee754_sqrtf", libs: "-lm -lgcc" },
    "x86_64" => { id: 3, ptr: 8, tool: "", ld: "-no-pie", libs: "",
                  cc: "-fpie -fcf-protection=none -fvisibility=hidden" }
  }.freeze
  # A function of the compiler's libraries, whose frame is not known
  UNKNOWN_FRAME = 256

  module_function

  def api = File.read(HEADER)[/^#define FMRB_NLIB_API (\d+)/, 1].to_i

  def fnv(text, h = 14695981039346656037)
    text.each_byte { |b| h = ((h ^ b) * 1099511628211) & 0xffffffffffffffff }
    h
  end

  def script(cpu, objects, includes, defines)
    t = cpu[:tool]
    flags = "#{COMMON} #{cpu[:cc]} -Isdk #{includes.map { |d| "-I#{d}" }.join(" ")} #{defines.map { |d| "'-D#{d}'" }.join(" ")}"
    out = +"set -e\n"
    objects.each { |c, o| out << "#{t}gcc #{flags} #{"-fno-builtin -fno-tree-loop-distribute-patterns" if o == "shim.o"} -c #{c} -o #{o}\n" }
    BASES.each_with_index do |base, i|
      out << "#{t}gcc #{cpu[:cc]} -nostdlib -static #{cpu[:ld]} -Wl,--defsym=NLIB_BASE=#{base} -Wl,--build-id=none -Wl,--gc-sections " \
             "-Wl,-e,fmrb_nlib_funcs -Wl,-T,nlib.ld #{objects.map(&:last).join(" ")} #{cpu[:libs]} -o #{i}.elf\n" \
             "#{t}objcopy -O binary -j .image #{i}.elf #{i}.bin\n"
    end
    out << "#{t}nm 0.elf > nm.txt\n#{t}objdump -t 0.elf > symbols.txt\n#{t}objdump -d 0.elf > code.lst\n"
  end

  def run(cpu, dir)
    gcc = "#{cpu[:tool]}gcc"
    if system("command -v #{gcc} > /dev/null 2>&1")
      out, st = Open3.capture2e("sh", "build.sh", chdir: dir)
    else
      image = ENV["NLIB_IMAGE"].to_s
      raise Error, "no #{gcc} on PATH, and no NLIB_IMAGE to run it in" if image.empty?
      out, st = Open3.capture2e("docker", "run", "--rm", "-u", "#{Process.uid}:#{Process.gid}", "-e", "HOME=/tmp",
                                "-v", "#{dir}:/work", "-w", "/work", "--entrypoint", "bash", image, "-c",
                                ". $IDF_PATH/export.sh > /dev/null 2>&1; sh build.sh")
    end
    return if st.success?
    missing = out.scan(/undefined reference to [`'](.+?)'/).flatten.uniq.sort
    raise Error, "not in the library, and not what a library may use: #{missing.join(", ")}" unless missing.empty?
    raise Error, "gcc failed:\n#{out}"
  end

  # "address flags section<TAB>size name" of objdump -t: what is in .variables
  def variables(symbols)
    symbols.lines.filter_map do |l|
      l =~ /^\h+ .{7} \.variables\t(\h+)\s+(?:\.hidden )?(\S+)$/ && $1.hex > 0 ? $2 : nil
    end
  end

  # [[offset, is it a lui], ...] of what moved with the base
  def relocs(a, b, cpu)
    ptr = cpu[:ptr]
    raise Error, "the two links differ in size" unless a.bytesize == b.bytesize && a.bytesize % 8 == 0
    form = ptr == 4 ? "V" : "Q<"
    list = []
    i = 0
    while i < a.bytesize
      if a[i, 2] == b[i, 2]
        i += 2
        next
      end
      x, y = [a, b].map { |s| s[i, ptr].unpack1(form) }
      moved = x && y && y - x == DELTA
      if moved && i % ptr == 0 && x.between?(BASES[0], BASES[0] + a.bytesize)
        list << [i, false]
      elsif moved && cpu[:id] == 1 && x & 0x7f == 0x37 && (x & 0xfffff000).between?(BASES[0], BASES[0] + a.bytesize + 0x1000)
        list << [i, true]
      else
        raise Error, format("an address of a kind that is not known at %#x", i)
      end
      i += ptr
    end
    list
  end

  # The deepest way down from any function, in bytes. A call through a pointer
  # may go to any function that nothing calls by name, but not to the exported
  # ones; the shim's go to the firmware, which has its own reserve.
  def max_stack(graphs, shim, exported)
    frames = {}
    calls = Hash.new { |h, k| h[k] = [] }
    graphs.each do |text|
      text.scan(/^node: \{ title: "([^"]+)" label: "([^"]*)"/) do |title, label|
        frames[title] = $1.to_i if label =~ /\\n(\d+) bytes \((?:static|dynamic,bounded)\)/
        raise Error, "#{title} has a frame without a bound (alloca or an array of a variable size); say --stack" if label.include?("(dynamic)")
      end
      text.scan(/^edge: \{ sourcename: "([^"]+)" targetname: "([^"]+)"/) { |from, to| calls[from] << to }
    end
    free = (frames.keys - calls.values.flatten).reject { |f| exported.include?(f[/[^:]+\z/]) }
    shim.scan(/^node: \{ title: "([^"]+)" label: "[^"]*\\n(\d+) bytes/) { |title, size| frames[title] = $2.to_i }
    shim.scan(/^edge: \{ sourcename: "([^"]+)" targetname: "([^"]+)"/) { |from, to| calls[from] << to unless to == "__indirect_call" }
    walk = lambda do |name, path, pointer|
      raise Error, "#{name} calls itself (#{(path + [name]).join(" > ")}); say --stack" if path.include?(name)
      if name == "__indirect_call"
        return 0 if pointer
        return [UNKNOWN_FRAME, *free.map { |f| path.include?(f) ? 0 : walk.call(f, path, true) }].max
      end
      return UNKNOWN_FRAME unless frames.key?(name)
      frames[name] + (calls[name].uniq.map { |to| walk.call(to, path + [name], pointer) }.max || 0)
    end
    frames.keys.map { |f| walk.call(f, [], false) }.max
  end

  # Returns { bytes:, image:, text:, relocs:, stack:, names: }
  def build(cpu_name, sources, out, includes: [], defines: [], stack: nil, keep: nil)
    cpu = CPUS[cpu_name] or raise Error, "no such CPU: #{cpu_name} (#{CPUS.keys.join(", ")})"
    work = lambda do |dir|
      dir = File.expand_path(dir)
      FileUtils.mkdir_p("#{dir}/sdk")
      FileUtils.cp(HEADER, "#{dir}/sdk")
      FileUtils.cp(["#{__dir__}/nlib.ld", "#{__dir__}/nlib_shim.c"], dir)
      dirs = (sources.map { |f| File.dirname(File.expand_path(f)) } + includes.map { |d| File.expand_path(d) }).uniq
      dirs.each_with_index do |d, i|
        FileUtils.mkdir_p("#{dir}/in#{i}")
        FileUtils.cp(Dir["#{d}/*.{c,h}"], "#{dir}/in#{i}")
      end
      objects = sources.each_with_index.map do |f, i|
        ["in#{dirs.index(File.dirname(File.expand_path(f)))}/#{File.basename(f)}", "u#{i}.o"]
      end
      objects << ["nlib_shim.c", "shim.o"]
      File.write("#{dir}/build.sh", script(cpu, objects, dirs.each_index.map { |i| "in#{i}" }, defines))
      run(cpu, dir)
      bad = variables(File.read("#{dir}/symbols.txt"))
      raise Error, "a library cannot have variables, as the apps share its code: #{bad.join(", ")}" unless bad.empty?
      raise Error, "a library cannot have variables" if File.read("#{dir}/symbols.txt") =~ /^\h+ .{7} \.variables\t0*[1-9a-f]/
      pack(cpu, dir, stack, out)
    end
    keep ? work.call(keep) : Dir.mktmpdir("fnl", &work)
  end

  # The C names of the functions in the list
  def exported(image, funcs, count, ptr, names)
    at = names.scan(/^(\h+) [tT] (\S+)$/).group_by { |a, _| a.hex - BASES[0] }
    (0...count).flat_map do |i|
      (at[image[funcs + ptr * (i * 3 + 2), ptr].unpack1(ptr == 4 ? "V" : "Q<")] || []).map(&:last)
    end
  end

  def pack(cpu, dir, stack, out)
    image, other = [0, 1].map { |i| File.binread("#{dir}/#{i}.bin") }
    list = relocs(image, other, cpu)
    form = cpu[:ptr] == 4 ? "V" : "Q<"
    list.each { |at, _| image[at, cpu[:ptr]] = [image[at, cpu[:ptr]].unpack1(form) - BASES[0]].pack(form) }
    names = File.read("#{dir}/nm.txt")
    text, funcs, funcs_end = %w[nlib_text_end fmrb_nlib_funcs nlib_funcs_end].map do |n|
      (names[/^(\h+) \w #{n}$/, 1] or raise Error, "no #{n}: is there an FMRB_NLIB_FUNCS list?").hex - BASES[0]
    end
    count, rest = (funcs_end - funcs).divmod(cpu[:ptr] * 3)
    raise Error, "the list of functions has a strange size" unless rest == 0 && count.between?(1, 64)
    stack ||= max_stack(Dir["#{dir}/u*.ci"].map { |f| File.read(f) }, File.read("#{dir}/shim.ci"),
                    exported(image, funcs, count, cpu[:ptr], names)) + 256
    stack = (stack + 15) & ~15
    head = ["FNL\1", api, cpu[:id], image.bytesize, text, list.size, funcs, count, text, stack, 0].pack("a4vvV8")
    body = image + list.map { |at, lui| at | (lui ? 1 : 0) }.pack("V*")
    data = head + [fnv(body, fnv(head))].pack("Q<") + body
    FileUtils.mkdir_p(File.dirname(out))
    File.binwrite(out, data)
    { bytes: data.bytesize, image: image.bytesize, text: text, relocs: list.size, stack: stack }
  end

  def main(argv)
    opts = { includes: [], defines: [] }
    cpu = out = nil
    files = []
    while (a = argv.shift)
      case a
      when "--cpu" then cpu = argv.shift
      when "-o" then out = argv.shift
      when "-I" then opts[:includes] << argv.shift
      when "-D" then opts[:defines] << argv.shift
      when "--stack" then opts[:stack] = Integer(argv.shift)
      when "--keep" then opts[:keep] = argv.shift
      when /\A-/ then abort "fnl: unknown option #{a}"
      else files << a
      end
    end
    abort "usage: fnl.rb --cpu CPU -o out.fnl [-I DIR] [-D NAME] [--stack N] [--keep DIR] a.c ..." unless cpu && out && !files.empty?
    r = build(cpu, files, out, **opts)
    puts "#{out}: #{r[:bytes]} bytes (code #{r[:text]}, constants #{r[:image] - r[:text]}, #{r[:relocs]} addresses), stack #{r[:stack]}"
  rescue Error => e
    abort "fnl: #{e.message}"
  end
end

Fnl.main(ARGV.dup) if $PROGRAM_NAME == __FILE__
