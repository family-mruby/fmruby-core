#!/usr/bin/env ruby
# Host tests of components/fmrb_mem: the pool handles of fmrb_alloc.c
# (doc/editor_overflow, and pools that grow by pages, doc/vm_mem_pages P3;
# handle_test.c, built against the real allocator and
# TLSF, the RTOS and log headers stood in by stub/) and the page allocator of
# fmrb_mempage.c (doc/vm_mem_pages; page_test.c), and the regions Family
# mruby adds to estalloc (est_region_test.c, the patched estalloc.c of
# lib/upstream; 64- and, where gcc can, 32-bit).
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

  # The boards' one-word table, and the hosted builds' long one (N11a).
  [["", "page_test"], ["-DFMRB_PLATFORM_HOSTED", "page_test_hosted"]].each do |define, name|
    pexe = File.join(tmp, name)
    ok = system("gcc", "-std=gnu11", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                *([define] unless define.empty?),
                "-I#{ROOT}/components/fmrb_mem",
                "-o", pexe,
                File.join(__dir__, "page_test.c"),
                "#{ROOT}/components/fmrb_mem/fmrb_mempage.c")
    abort "fmrb_mem: #{name} build failed" unless ok
    out, err, st = Open3.capture3(pexe)
    puts "#{name}: #{out}"
    abort "#{err.lines.last(40).join}fmrb_mem: #{name} FAILED" unless st.success?
  end

  # estalloc.h is upstream's, in the picoruby checkout (rake setup lays it out).
  est_inc = "#{ROOT}/components/picoruby-esp32/picoruby/mrbgems/picoruby-machine/lib/estalloc"
  est_src = "#{ROOT}/lib/upstream/patch/picoruby-machine/lib/estalloc/estalloc.c"
  [["", true], ["-m32", false]].each do |flag, required|
    eexe = File.join(tmp, "est_region_test#{flag}")
    args = ["gcc", *([flag] unless flag.empty?), "-std=gnu11", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
            "-fsanitize=address,undefined", "-I#{est_inc}", "-o", eexe,
            File.join(__dir__, "est_region_test.c"), est_src]
    _, berr, bst = Open3.capture3(*args)
    unless bst.success?
      abort "#{berr}fmrb_mem: est_region_test#{flag} build failed" if required
      puts "est_region_test#{flag}: skipped (this gcc cannot build it)"
      next
    end
    out, err, st = Open3.capture3(eexe)
    puts "#{out.chomp}#{flag.empty? ? '' : " [#{flag}]"}"
    abort "#{err.lines.last(40).join}fmrb_mem: est_region_test#{flag} FAILED" unless st.success?
  end
end
