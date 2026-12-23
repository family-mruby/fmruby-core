# The generated FFT against the same work written by hand with the same checks
# (paot_fft_ary of the M0 probe). PAOT_HAND is the directory of that file; it
# is not part of this gem. Prints numbers, judges only that both agree.
def speed
  hand = ENV["PAOT_HAND"] or return puts("speed: skipped, no PAOT_HAND")
  source = File.read("#{__dir__}/subjects/fft_q15.rb")
  Object.class_eval(source) unless Object.const_defined?(:FftCoreQ15)
  Harness.compile("speed", source)
  core = FftCoreQ15.new(512)
  core.load(Array.new(512) { |i| (12_000 * Math.sin(2 * Math::PI * 37 * i / 512)).round }.pack("s<*"))
  arrays = %i[@re @im @cos @sin @window @rev @samples].map { |n| core.instance_variable_get(n) }
  File.write("#{Harness::WORK}/speed_data.h", <<~C)
    #define N 512
    __attribute__((unused)) static const int data_len[7] = { #{arrays.map(&:size).join(", ")} };
    __attribute__((unused)) static const int data[7][N] = {
    #{arrays.map { |a| "{ #{a.join(", ")} }" }.join(",\n")}
    };
  C
  exe = "#{Harness::WORK}/speed.exe"
  [%w[-O2], %w[-Os], (%w[-m32 -O2] if Harness.m32?)].compact.each do |flags|
    objs = [["#{Harness::WORK}/speed.c", []], ["#{__dir__}/speed.c", []], ["#{__dir__}/speed_hand.c", ["-I#{hand}"]], ["#{hand}/paot_kernels.c", ["-w"]]].each_with_index.map do |(f, more), i|
      o = "#{Harness::WORK}/speed#{i}.o"
      Harness.sh(PaotBuild::CC, *Harness::WARN, *flags, *more, "-I#{Harness::GEM}/include", "-I#{Harness::WORK}", "-c", f, "-o", o)
      o
    end
    Harness.sh(PaotBuild::CC, *flags, *objs, "-lm", "-o", exe)
    gen, by_hand = Harness.sh(exe).split.map(&:to_f)
    puts format("speed %-9s 512-point FFT: generated %.2f us, by hand %.2f us, %.2f times", flags.join(" "), gen, by_hand, gen / by_hand)
  end
end
