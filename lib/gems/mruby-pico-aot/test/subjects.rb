# Three programs that exist outside this gem: a Q15 FFT, an integer raycaster
# and the debris of a game. The state is made by CRuby (their constructors use
# Math.sin), then every native method runs once in C, CRuby and mruby.
module Subjects
  module_function

  def state(o, copy = true)
    h = o.instance_variables.to_h { |n| [n.to_s, o.instance_variable_get(n)] }
    copy ? h.transform_values { |v| v.is_a?(Array) || v.is_a?(String) ? v.dup : v } : h
  end

  def wave(kind, n, rnd)
    v = Array.new(n) do |i|
      case kind
      when :sine then (12_000 * Math.sin(2 * Math::PI * 37 * i / n) + 8_000 * Math.sin(2 * Math::PI * 101.3 * i / n)).round
      when :square then i / 8 % 2 == 0 ? 32_767 : -32_768
      when :noise then rnd.rand(-32_768..32_767)
      else 0
      end
    end
    v.pack("s<*")
  end

  def fft(rnd)
    [[512, :sine], [512, :square], [512, :noise], [64, :noise], [8, :zero]].flat_map do |n, kind|
      core = FftCoreQ15.new(n)
      bytes = wave(kind, n, rnd)
      list = [["load", [bytes], state(core), true]]
      core.load(bytes)
      list << ["forward", [], state(core), true]
      list << ["run", [2], state(core), true] if n < 512
      core.forward
      list << ["magnitudes_into", ["\0" * n], state(core), true]
      core.magnitudes_bytes
      list
    end + [0, 1, 2, 99, 100, 2**31 - 1].map { |v| ["isqrt", [v], state(FftCoreQ15.new(8)), false] }
  end

  def raycast(rnd)
    map = Array.new(16 * 16) { |i| x = i % 16; y = i / 16; x == 0 || y == 0 || x == 15 || y == 15 ? 1 + x % 3 : (rnd.rand(5) == 0 ? 2 : 0) }
    map[17] = 0
    core = RaycastCore.new(map.pack("C*"), 16, 16, 1)
    Array.new(40) do |i|
      at = i == 0 ? [384, 384, 0] : [rnd.rand(0..4095), rnd.rand(0..4095), rnd.rand(-720..720)]
      ["cast_packed", at, state(core), false]
    end + [[-1, 0], [3, 16], [5, 5]].map { |a| ["map_at", a, state(core), false] }
  end

  def debris(rnd)
    o = Debris.allocate
    list = Array.new(30) do |i|
      if i % 10 == 0
        o.instance_variable_set(:@d, Array.new(1600) { |j| j % 10 == 9 ? rnd.rand(0..35) : rnd.rand(-2000..2000) })
        o.instance_variable_set(:@dfirst, rnd.rand(160))
        o.instance_variable_set(:@dcount, rnd.rand(161))
        o.instance_variable_set(:@ground, i != 10)
      end
      c = ["move_debris", [], state(o), true]
      o.move_debris
      c
    end
    list + [[0xff, 11], [0xe3, 5], [0, 3]].map { |a| ["dim", a, state(o), false] }
  end
end

def subjects
  rnd = Random.new(1)
  sources = %w[fft_q15 raycast debris].map { |n| File.read("#{__dir__}/subjects/#{n}.rb") }
  sources.each { |s| Object.class_eval(s) }
  source = sources.join("\n")
  notes = Harness.compile("subjects", source)
  return unless check(notes.empty?, "the subjects are compiled", notes.join("\n"))
  cases = { "FftCoreQ15" => Subjects.fft(rnd), "RaycastCore" => Subjects.raycast(rnd), "Debris" => Subjects.debris(rnd) }.flat_map do |cls, l|
    l.each_with_index.map { |(m, args, iv, void), i| Harness::Case.new(id: "#{cls}#{i}", cls: cls, meth: m, args: args, iv: iv, void: void) }
  end
  c = Harness.run_c("subjects", cases)
  c2 = Harness.run_c("subjects", cases, ["-O2"])
  MACHINES.each { |m| m.compare("subjects", cases, c) }
  ruby = Harness.engines.to_h { |en| [en, Harness.run_ruby("subjects", source, cases, en)] }
  cases.each do |k|
    got = c[k.id]
    title = "#{k.cls}##{k.meth} (#{k.id})"
    check(got.start_with?("ok") && got == c2[k.id], "#{title}: C", got[0, 300])
    ruby.each { |en, r| check(got == r[k.id], "#{title} (#{en})", "C:    #{got[0, 300]}\nRuby: #{r[k.id].to_s[0, 300]}") }
  end
  puts "subjects: #{cases.size} calls of 3 programs, the same in C, #{Harness.engines.join(" and ")}"
end
