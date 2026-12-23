# The M0 measurements of doc/pico_aot, written to /tmp/paot.txt and the log.
class PaotM0App < FmrbApp
  BLOB = "/app/test/paot_blob.bin"
  N = 512

  def on_create
    @step = 0
    ::FftNative.micros # the gem that carries the probe is initialised on first use
    @lines = []
  end

  def say(s)
    Log.info("PAOT #{s}")
    @lines << s
    File.open("/tmp/paot.txt", "w") { |f| f.write(@lines.join("\n") + "\n") }
  end

  def us
    FmrbApp.uptime_us
  end

  def ruby_nop(b)
    0
  end

  def ruby_advance(pos, vel, n)
    moved = 0
    i = 0
    while i < n
      if vel[i] != 0
        pos[i] = pos[i] + vel[i]
        moved += 1
      end
      i += 1
    end
    moved
  end

  # Microseconds of one call, the empty loop taken off.
  def per_call(kind)
    n = 2000
    i = 0
    t = us
    i += 1 while i < n
    base = us - t
    i = 0
    t = us
    if kind == :ruby
      while i < n
        ruby_nop(true)
        i += 1
      end
    else
      b = kind == :blob
      while i < n
        ::PaotProbe.nop(b)
        i += 1
      end
    end
    (us - t - base) * 1000 / n
  end

  def fft_set
    core = FftCoreQ15.new(N)
    core.load(Fmrb::Fft.sine(size: N))
    names = [:@re, :@im, :@cos, :@sin, :@window, :@rev, :@samples]
    [core, names.map { |x| core.instance_variable_get(x) }]
  end

  def fft(label, blob, checked, iters, cold)
    core, set = fft_set
    t = ::PaotProbe.fft(blob, checked, set, N, iters, cold)
    ok = core.magnitudes_bytes == @want
    say("fft #{label} iters=#{iters} us=#{t / iters} same=#{ok}")
  end

  def on_update
    case @step
    when 0
      code = File.open(BLOB, "r") { |f| f.read }
      say("blob bytes=#{code.bytesize}")
      say("load #{::PaotProbe.load(code).inspect}")
    when 1
      say("nop blob=#{::PaotProbe.nop(true)}")
      3.times { say("call ns ruby=#{per_call(:ruby)} flash=#{per_call(:flash)} psram=#{per_call(:blob)}") }
    when 2
      [16, 64, 256, 1024].each do |n|
        r = nil
        out = [:ruby, false, true].map do |k|
          pos = Array.new(n) { |i| i * 3 }
          vel = Array.new(n) { |i| i % 4 }
          t = us
          c = nil
          8.times { c = k == :ruby ? ruby_advance(pos, vel, n) : ::PaotProbe.advance(k, pos, vel, n) }
          t = us - t
          r ||= [c, pos]
          "#{k}=#{t / 8}us#{r == [c, pos] ? "" : " DIFFERS"}"
        end
        say("advance n=#{n} #{out.join(" ")}")
      end
    when 3
      core, _set = fft_set
      t = us
      core.run(1)
      say("fft mruby us=#{us - t}")
      @want = core.magnitudes_bytes
      in_ = Fmrb::Fft.sine(size: N)
      [:c_q15, :spinel_q15, :c].each do |b|
        f = Fmrb::Fft.new(size: N, backend: b)
        f.run(in_, 1)
        say("fft #{f.backend} us=#{f.run(in_, 20)[0] / 20}")
      end
    when 4, 5, 6
      # one transform per input, so the set is fresh each time; the spread is
      # what the three rounds show
      [false, true].each do |checked|
        [false, true].each do |blob|
          l = "#{checked ? "checked" : "raw"} #{blob ? "psram" : "flash"}"
          fft(l, blob, checked, 1, false)
          fft(l + " cold", blob, checked, 1, true)
        end
      end
      [false, true].each do |checked|
        [false, true].each do |blob|
          _c, set = fft_set
          t = ::PaotProbe.fft(blob, checked, set, N, 20, false)
          say("fft20 #{checked ? "checked" : "raw"} #{blob ? "psram" : "flash"} us=#{t / 20}")
        end
      end
    when 7
      { "range" => [[1, 2], [1, 1], 3], "type" => [[1, "a"], [1, 1], 2],
        "nil" => [[1, nil], [1, 1], 2], "overflow" => [[2147483647], [1], 1],
        "big" => [[1 << 40], [1], 1], "float" => [[1.5], [1], 1] }.each do |k, a|
        begin
          ::PaotProbe.advance(true, a[0], a[1], a[2])
          say("error #{k}: NOT RAISED")
        rescue => e
          say("error #{k}: #{e.class} #{e.message}")
        end
      end
      ::PaotProbe.stop(true)
      begin
        ::PaotProbe.advance(true, [1], [1], 1)
        say("stop: NOT RAISED")
      rescue => e
        say("stop: #{e.message}")
      end
      ::PaotProbe.stop(false)
      a = [1, 2, 3, 4] * 8
      b = a.dup
      ::PaotProbe.advance(true, b, [1] * 32, 32)
      say("shared copy kept=#{a == [1, 2, 3, 4] * 8}")
      ::PaotProbe.unload
      say("done")
      stop
      return 100
    end
    @step += 1
    30
  end
end
