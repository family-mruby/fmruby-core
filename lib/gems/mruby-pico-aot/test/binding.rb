# The binding in a host mruby: binding_test.rb with the unit linked in, under
# ASan and UBSan, and once more with a compiled file (tools/paotblob).
def binding
  unless Harness::MRUBY
    puts "binding: skipped, it needs PAOT_MRUBY and PAOT_MRUBY_SRC"
    return
  end
  dir = Harness::WORK
  gem = Harness::GEM
  FileUtils.mkdir_p(dir)
  build = File.expand_path("../..", Harness::MRUBY)
  subject = "#{__dir__}/binding_subject.rb"
  out, st = Open3.capture2e(PaotBuild.paotc, subject, "-o", "#{dir}/binding.c")
  return check(false, "compiling binding_subject.rb", out) unless st.success?

  srcs = Dir["#{gem}/src/paot_*.c"].sort
  incs = ["#{gem}/include", "#{gem}/src", "#{build}/include", "#{ENV["PAOT_MRUBY_SRC"]}/include"].map { |d| "-I#{d}" }
  exe = "#{dir}/binding.exe"
  Harness.sh(PaotBuild::CC, *Harness::WARN, "-Wno-unused-parameter", "-g", "-O1", *Harness::SAN, "-DMRB_NO_BOXING", "-DMRB_INT64", "-DMRB_UTF8_STRING", *incs,
             "#{__dir__}/binding.c", "#{dir}/binding.c", *srcs, "#{build}/lib/libmruby.a", "-lm", "-o", exe)
  blob = "#{dir}/binding.paot"
  blobs = RbConfig::CONFIG["host_cpu"] == "x86_64"
  if blobs
    out, st = Open3.capture2e(RbConfig.ruby, "#{gem}/tools/paotblob", subject, "--cpu", "host", "-o", blob)
    blobs = check(st.success?, "paotblob", out)
  end
  line = File.readlines(subject).index { |l| l.include?("z = @n * k") } + 1
  counts = [nil, *(blobs ? [blob] : [])].map do |b|
    File.write("#{dir}/binding_pre.rb", "$line_of_range = #{line}\n$blob = #{b.inspect}\n$source = #{subject.inspect}\n")
    out, st = Open3.capture2e({ "ASAN_OPTIONS" => "detect_leaks=1" }, exe, "#{dir}/binding_pre.rb", subject, "#{__dir__}/binding_test.rb")
    check(st.success? && out =~ /^ok \d+$/ && out !~ /runtime error|Sanitizer/, "the binding#{b ? " with a compiled file" : ""}", out)
    out[/^ok (\d+)/, 1]
  end
  puts "binding: #{counts.compact.join(" and ")} checks (linked in#{blobs ? ", from a compiled file" : ""})"
end
