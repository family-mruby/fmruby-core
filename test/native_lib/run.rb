#!/usr/bin/env ruby
# The tool that makes .fnl files (tools/native_lib) and the loader that reads
# them (components/fmrb_nlib), with the host's gcc: rake native_lib:test.
# x86-64 Linux only, as the test runs the code it loads.
require "fileutils"
require_relative "../../tools/native_lib/build_gem"

ROOT = File.expand_path("../..", __dir__)
WORK = "#{ROOT}/tmp/native_lib/test"

unless RUBY_PLATFORM =~ /x86_64-linux/ && system("command -v gcc > /dev/null")
  puts "native_lib: skipped, not an x86-64 Linux with gcc"
  exit
end
exit 1 unless system("ruby", "#{__dir__}/install_test.rb")
FileUtils.rm_rf(WORK)
FileUtils.mkdir_p(["#{WORK}/include", "#{WORK}/files"])

def refused(name, text, wanted)
  File.write("#{WORK}/#{name}.c", "#include <stdlib.h>\n#include \"fmrb_nlib.h\"\n#{text}\nFMRB_NLIB_FUNCS = { { \"f\", \"i>i\", f } };\n")
  Fnl.build("x86_64", ["#{WORK}/#{name}.c"], "#{WORK}/#{name}.fnl")
  abort "native_lib: #{name} was not refused"
rescue Fnl::Error => e
  abort "native_lib: #{name}: #{e.message}" unless e.message =~ wanted
end
head = "static const char *f(const fmrb_nlib_value_t *a, fmrb_nlib_value_t *r)"
refused("variable", "static int counter;\n#{head} { r->i = counter++ + a[0].i; return NULL; }", /variables.*: counter\z/)
refused("missing", "#{head} { (void)a; r->i = getenv(\"A\") != NULL; return NULL; }", /may use: getenv\z/)
refused("recursion", "static __attribute__((noinline)) int64_t g(int64_t n) { return n < 2 ? n : g(n - 1) + g(n - 2) * n; }\n" \
                     "#{head} { r->i = g(a[0].i); return NULL; }", /calls itself/)

top = NativeGem.build("#{__dir__}/check", cpus: ["x86_64"], out: WORK)
%w[fmrb_attr fmrb_hal_file fmrb_limits fmrb_log fmrb_rtos].each { |h| File.write("#{WORK}/include/#{h}.h", "#include \"stub.h\"\n") }
nlib = "#{ROOT}/components/fmrb_nlib"
sh = ["gcc", "-std=gnu11", "-g", "-O1", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
      "-I#{WORK}/include", "-I#{__dir__}/stub", "-I#{nlib}", "-I#{ROOT}/sdk/c",
      "#{__dir__}/load_test.c", "#{nlib}/fmrb_nlib_loader.c", "#{nlib}/nlib_image.c", "#{nlib}/platform/posix/nlib_exec_posix.c",
      "-Wl,--wrap=nlib_exec_alloc,--wrap=nlib_exec_free", "-pthread", "-o", "#{WORK}/load_test"]
exit 1 unless system(*sh)
exit system({ "ASAN_OPTIONS" => "detect_leaks=0" }, "#{WORK}/load_test", "#{WORK}/files", "#{top}/native/x86_64.fnl") ? 0 : 1
