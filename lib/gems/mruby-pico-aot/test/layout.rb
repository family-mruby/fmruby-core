# The rules about the code itself: the value's layout is mruby's, nothing
# outside this gem is used, and the compiler can run on the board.
def layout
  gem = Harness::GEM
  dir = Harness::WORK
  FileUtils.mkdir_p(dir)
  if (src = ENV["PAOT_MRUBY_SRC"])
    out, st = Open3.capture2e(PaotBuild::CC, "-std=gnu11", "-DMRB_NO_BOXING", "-DMRB_INT64", "-I#{src}/include", "-I#{File.expand_path("../../include", Harness::MRUBY)}",
                              "-I#{gem}/include", "-c", "#{__dir__}/abi_check.c", "-o", "#{dir}/abi_check.o")
    check(st.success?, "paot_val is mrb_value", out)
  end

  own = Dir["#{gem}/{compiler,include,src,tools}/*"].select { |f| File.file?(f) }
  used = own.flat_map { |f| File.readlines(f).grep(/^\s*#\s*include/).map { |l| "#{File.basename(f)}: #{l.strip}" } }
  check(used.none? { |l| l =~ /fmrb|esp_|freertos/i }, "no header of Family mruby or ESP-IDF", used.grep(/fmrb|esp_|freertos/i).join("\n"))
  named = (own + Dir["#{gem}/{mrbgem.rake,test/**/*}"].select { |f| File.file?(f) } - [__FILE__]).select { |f| File.read(f) =~ /fmrb_|FMRB_|esp_cache|heap_caps/ }
  check(named.empty?, "no name of Family mruby's or ESP-IDF's functions in the gem", named.join("\n"))
  bind = Dir["#{gem}/src/*"] + ["#{gem}/include/paot_bind.h"]
  mruby = used.grep(/mruby/).reject { |l| bind.any? { |f| l.start_with?("#{File.basename(f)}:") } }
  check(mruby.empty?, "no header of mruby outside the binding and the tests", mruby.join("\n"))
  tts = own.reject { |f| f.end_with?("paot_rt.h") || bind.include?(f) }.select { |f| File.read(f) =~ /MRB_TT|MRB_NO_BOXING/ }
  check(tts.empty?, "the layout of a value is in paot_rt.h only", tts.join("\n"))
  bad = own.select { |f| File.read(f) =~ /[^\x00-\x7f]/n }
  check(bad.empty?, "comments are ASCII", bad.join("\n"))

  # No allocation, output or other libc surprise in the compiler
  objs = PaotBuild.sources.map { |s| "#{PaotBuild::DIR}/obj/#{File.basename(s)}.o" }
  outside = objs.flat_map { |o| Harness.sh("nm", "-u", o).scan(/U (\S+)/).flatten }.uniq
  allowed = /\A(pm_\w+|paot_\w+|[px]g_\w+|mem(cpy|set|cmp|move|chr)|str(len|cmp|chr|cspn)|_?setjmp|longjmp|__stack_chk_fail|_GLOBAL_OFFSET_TABLE_|__longjmp_chk|fmodf?|sqrtf?)\z/
  check(outside.all? { |s| s =~ allowed }, "the compiler calls only Prism and string functions", outside.reject { |s| s =~ allowed }.join(" "))
  data = objs.flat_map { |o| Harness.sh("objdump", "-t", o).lines.grep(/ O (\.data|\.bss|\.data\.rel|\*COM\*)\s/) }
  check(data.empty?, "the compiler has no variables of its own", data.join)

  # Without the P4's gcc -m32 is the nearest thing to the board's frame sizes
  m32 = Harness.m32?
  (Rv32.missing ? PaotBuild.sources : []).each do |s|
    out, st = Open3.capture2e(PaotBuild::CC, *PaotBuild::WARN, *(m32 ? ["-m32"] : []), "-Os", "-Wframe-larger-than=256",
                              *PaotBuild.includes, "-c", s, "-o", "#{dir}/frame.o")
    check(st.success?, "frames of at most 256 bytes: #{File.basename(s)}", out)
  end

  # Out of memory at any allocation: an answer, not a crash, and no leak
  lib = Dir["#{PaotBuild::DIR}/obj/prism_*.o"]
  Harness.sh(PaotBuild::CC, *PaotBuild::WARN, "-g", "-fsanitize=address,undefined", *PaotBuild.includes, "#{__dir__}/oom.c", *PaotBuild.sources, *lib, "-lm", "-o", "#{dir}/oom")
  out, st = Open3.capture2e("#{dir}/oom", "#{__dir__}/subjects/fft_q15.rb")
  check(st.success?, "running out of memory", out)
  puts "layout: checked#{Rv32.missing ? " (frames of #{m32 ? "-m32" : "64-bit"} code, not of the P4's)" : ""}; #{out.strip}"
end
