#!/usr/bin/env ruby
# Host test of the pool handles of components/fmrb_mem/fmrb_alloc.c
# (doc/editor_overflow): builds handle_test.c with the host gcc against the
# real allocator and TLSF, the RTOS and log headers stood in by stub/.
#
#   ruby test/fmrb_mem/run.rb        (or: rake fmrb_mem:test)

require "open3"
require "tmpdir"

ROOT = File.expand_path("../..", __dir__)

Dir.mktmpdir("fmrb_mem") do |tmp|
  exe = File.join(tmp, "handle_test")
  ok = system("gcc", "-std=gnu11", "-O1", "-g", "-Wall", "-Werror", "-fsanitize=address,undefined",
              "-DCONFIG_IDF_TARGET_LINUX",
              "-I#{__dir__}/stub",
              "-I#{ROOT}/components/fmrb_mem",
              "-I#{ROOT}/components/fmrb_common/include",
              "-I#{ROOT}/components/mem_allocator/include",
              "-o", exe,
              File.join(__dir__, "handle_test.c"),
              "#{ROOT}/components/fmrb_mem/fmrb_alloc.c",
              "#{ROOT}/components/mem_allocator/fmrb_tlsf.c")
  abort "fmrb_mem: build failed" unless ok
  # The allocator's own error lines (the refused handles are expected) only
  # when the test fails.
  out, err, st = Open3.capture3({ "ASAN_OPTIONS" => "detect_leaks=0" }, exe)
  puts out
  abort "#{err.lines.last(40).join}fmrb_mem: FAILED" unless st.success?
end
