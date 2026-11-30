#!/usr/bin/env ruby
# Host test of fmrb_printf (doc/lean_printf): builds test/lean_printf/printf_test.c
# with the host gcc and compares fmrb_vsnprintf with the host C library over a
# generated matrix of formats and values, at every buffer size.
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
end
