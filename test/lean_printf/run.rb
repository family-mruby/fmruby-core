#!/usr/bin/env ruby
# Host test of fmrb_printf (doc/archive/lean_printf): builds test/lean_printf/printf_test.c
# with the host gcc and compares fmrb_vsnprintf with the host C library over a
# generated matrix of formats and values, at every buffer size. Then
# console_test.c checks that FMRB_CONSOLE_LOGx prints the same line as
# ESP_LOGx (the hosted log port; timestamps masked).
#
#   ruby test/lean_printf/run.rb        (or: rake lean_printf:test)

require "tmpdir"

ROOT = File.expand_path("../..", __dir__)
common = File.join(ROOT, "components/fmrb_common")

Dir.mktmpdir("lean_printf") do |tmp|
  exe = File.join(tmp, "printf_test")
  ok = system("gcc", "-std=gnu11", "-O1", "-Wall", "-Werror",
              "-I#{common}/include", "-o", exe,
              File.join(__dir__, "printf_test.c"), "#{common}/src/fmrb_printf.c")
  abort "lean_printf: build failed" unless ok
  system(exe) or abort "lean_printf: FAILED"

  cexe = File.join(tmp, "console_test")
  ok = system("gcc", "-std=gnu11", "-O1", "-Wall", "-Werror", "-DFMRB_PLATFORM_HOSTED",
              "-I#{common}/include", "-o", cexe, File.join(__dir__, "console_test.c"),
              "#{common}/src/fmrb_log_console.c", "#{common}/platform/hosted/fmrb_log_port_hosted.c",
              "#{common}/src/fmrb_printf.c")
  abort "lean_printf: console build failed" unless ok
  out = IO.popen([cexe], &:read)
  abort "lean_printf: console test did not finish" unless $?.success? && out.end_with?("=== END\n")
  # Split into cases: the lines after "=== A" against those after "=== B".
  cases = out.split("=== A\n").drop(1).map { |c| c.sub("=== END\n", "").split("=== B\n", -1) }
  mask = ->(s) { s.gsub(/^([EWIDV]) \(\d+\) /, '\1 (T) ') }
  bad = cases.each_with_index.reject { |(a, b), _| b && mask.(a) == mask.(b) }
  bad.first(5).each { |(a, b), i| puts "FAIL console case #{i}: #{a.inspect} vs #{b.inspect}" }
  abort "lean_printf: console FAILED" unless bad.empty?
  puts "lean_printf console: #{cases.size} cases, 0 failures"
end
