# What the tests share: cases, and running them in C, CRuby and mruby.
require "fileutils"
require "open3"
require "rbconfig"
require_relative "../tools/build"

module Harness
  GEM = PaotBuild::GEM
  WORK = File.join(PaotBuild::DIR, "test")
  MRUBY = ENV["PAOT_MRUBY"]
  WARN = %w[-std=gnu11 -Wall -Wextra -Werror -ffp-contract=off].freeze
  SAN = %w[-fsanitize=address,undefined -fno-sanitize-recover=all].freeze

  # One call. args and iv values are Ruby values; an Array or a String is
  # passed as an object (the same object twice when it is the same one).
  Case = Struct.new(:id, :cls, :meth, :args, :iv, :void, :freeze, :stop, keyword_init: true)

  # A double by its bits, for the driver: which NaN it is matters
  Bits = Struct.new(:n)

  module_function

  def objects(c)
    (c.args + c.iv.values).select { |v| v.is_a?(Array) || v.is_a?(String) }.uniq(&:object_id)
  end

  def word(v, objs)
    case v
    when Array, String then "o#{objs.index { |o| o.equal?(v) }}"
    when Integer then "i#{v}"
    when Bits then "x%016x" % v.n
    when Float then v.nan? ? "fnan" : v.infinite? ? (v > 0 ? "finf" : "f-inf") : "f#{"%a" % v}"
    when true then "T"
    when false then "F"
    else "N"
    end
  end

  def driver_text(cases)
    cases.map do |c|
      objs = objects(c)
      t = ["case #{c.id} #{c.cls} #{c.meth}"]
      objs.each do |o|
        t << (o.is_a?(String) ? "obj S #{o.bytesize} #{o.bytes.join(" ")}" : "obj A #{o.size} #{o.map { |v| word(v, objs) }.join(" ")}")
      end
      Array(c.freeze).each { |f| t << "freeze #{f}" }
      c.args.each { |v| t << "arg #{word(v, objs)}" }
      c.iv.each { |k, v| t << "iv #{k} #{word(v, objs)}" }
      t << "stop #{c.stop}" if c.stop
      (t << "run").join("\n") + "\n"
    end.join
  end

  def literal(v, objs)
    case v
    when Array, String then "o#{objs.index { |o| o.equal?(v) }}"
    when Float then v.nan? ? "(0.0 / 0.0)" : v.infinite? ? (v > 0 ? "(1.0 / 0.0)" : "(-1.0 / 0.0)") : v.inspect
    when -9223372036854775808 then "(-9223372036854775807 - 1)"
    else v.inspect
    end
  end

  # source: the program; the classes get paot_set / paot_get for the ivars of
  # their cases
  def ruby_text(source, cases)
    sets = cases.group_by(&:cls).map do |cls, cs|
      names = cs.flat_map { |c| c.iv.keys }.uniq
      list = names.each_with_index.map { |n, i| "#{n} = v[#{i}]" }.join("; ")
      "class #{cls}\ndef paot_set(v)\n#{list}\nend\ndef paot_get\n[#{names.join(", ")}]\nend\nend\n"
    end
    calls = cases.map do |c|
      names = cases.select { |d| d.cls == c.cls }.flat_map { |d| d.iv.keys }.uniq
      objs = objects(c)
      made = objs.each_with_index.map do |o, i|
        "o#{i} = " + (o.is_a?(String) ? "T.str(#{o.bytes.inspect})" : "[#{o.map { |v| literal(v, objs) }.join(", ")}]")
      end
      ivs = names.map { |n| c.iv.key?(n) ? literal(c.iv[n], objs) : "nil" }
      "def paot_case_#{c.id}\n#{made.join("\n")}\n" \
        "T.run(\"#{c.id}\", #{c.void ? true : false}, #{c.cls}.allocate, [#{ivs.join(", ")}], [#{(0...objs.size).map { |i| "o#{i}" }.join(", ")}]) " \
        "{ |me| me.#{c.meth}(#{c.args.map { |v| literal(v, objs) }.join(", ")}) }\nend\npaot_case_#{c.id}\n"
    end
    # paot_set in one class is per class, so every case names the same ivars
    File.read("#{__dir__}/prelude.rb") + source + "\n" + sets.join + calls.join
  end

  def sh(*cmd)
    out, err, st = Open3.capture3(*cmd)
    abort "#{cmd.join(" ")}\n#{(err.empty? ? out : err).lines.first(40).join}" unless st.success?
    out
  end

  # { "id" => "rest of the line" }
  def outcomes(text)
    text.b.lines.to_h { |l| l.chomp.split(" ", 2) }
  end

  # With opt false the code is NAME.plain.c, for run_c("NAME.plain", ...)
  def compile(name, source, opt: true, consts: nil)
    FileUtils.mkdir_p(WORK)
    rb = "#{WORK}/#{name}.rb"
    File.write(rb, source)
    notes, st = Open3.capture2e(PaotBuild.paotc, rb, "-o", "#{WORK}/#{name}#{".plain" unless opt}.c", *("--no-opt" unless opt), *(["--consts", consts] if consts))
    abort "paotc: #{notes}" unless [0, 1].include?(st.exitstatus)
    notes.lines.map { |l| l.chomp.delete_prefix("#{rb}:") }
  end

  def run_c(name, cases, flags = ["-O1", "-g", *SAN])
    exe = "#{WORK}/#{name}.exe"
    File.write("#{WORK}/#{name}.cases", driver_text(cases))
    sh(PaotBuild::CC, *WARN, *flags, "-I#{GEM}/include", "#{WORK}/#{name}.c", "#{__dir__}/driver.c", "-lm", "-o", exe)
    outcomes(sh(exe, "#{WORK}/#{name}.cases"))
  end

  def run_ruby(name, source, cases, engine)
    path = "#{WORK}/#{name}.#{engine}.rb"
    File.write(path, ruby_text(source, cases))
    cmd = engine == :mruby ? [MRUBY] : [RbConfig.ruby, "-W0", "--disable-gems"]
    outcomes(sh(*cmd, path))
  end

  # A 32-bit program is nearer to the board than a 64-bit one
  def m32?
    return @m32 unless @m32.nil?
    FileUtils.mkdir_p(WORK)
    File.write("#{WORK}/m32.c", "#include <stdio.h>\nint main(void) { return 0; }\n")
    @m32 = system(PaotBuild::CC, "-m32", "#{WORK}/m32.c", "-o", "#{WORK}/m32.exe", err: File::NULL) && !!system("#{WORK}/m32.exe")
  end

  def engines = MRUBY ? %i[cruby mruby] : %i[cruby]
end
