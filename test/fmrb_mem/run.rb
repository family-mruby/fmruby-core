#!/usr/bin/env ruby
# Host tests of components/fmrb_mem: the pool handles of fmrb_alloc.c
# (doc/editor_overflow; handle_test.c, built against the real allocator and
# TLSF, the RTOS and log headers stood in by stub/) and the page allocator of
# fmrb_mempage.c (doc/vm_mem_pages; page_test.c).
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

  pexe = File.join(tmp, "page_test")
  ok = system("gcc", "-std=gnu11", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
              "-I#{ROOT}/components/fmrb_mem",
              "-o", pexe,
              File.join(__dir__, "page_test.c"),
              "#{ROOT}/components/fmrb_mem/fmrb_mempage.c")
  abort "fmrb_mem: page_test build failed" unless ok
  out, err, st = Open3.capture3(pexe)
  puts out
  abort "#{err.lines.last(40).join}fmrb_mem: page_test FAILED" unless st.success?
end
