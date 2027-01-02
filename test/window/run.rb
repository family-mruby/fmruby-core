#!/usr/bin/env ruby
# Host tests of maximizing a window (doc/window_maximize):
#   main.c          the layouts' arithmetic (main/app/fmrb_layout_geom.c; gcc,
#                   UBSan and ASan)
#   router_test.rb  the kernel's presses on the button and the title (the real
#                   input_router.rb on host Ruby)
# and that the button's place is the same in both.
#
#   ruby test/window/run.rb        (or: rake window:test)

require "tmpdir"

ROOT = File.expand_path("../..", __dir__)

geom = File.read(File.join(ROOT, "components/fmrb_common/include/fmrb_layout_geom.h"))
router = File.read(File.join(ROOT, "main/ruby/kernel/fmrb_kernel/input_router.rb"))
{ "FMRB_MAX_BTN_CX_OFFSET" => "MAX_BUTTON_CX", "FMRB_MAX_BTN_CY" => "MAX_BUTTON_CY",
  "FMRB_MAX_BTN_HIT_R" => "MAX_BUTTON_REACH" }.each do |c, r|
  a = geom[/^#define #{c} (\d+)/, 1]
  b = router[/^  #{r} = (\d+)/, 1]
  abort "window: #{c} is #{a.inspect} in fmrb_layout_geom.h, #{r} #{b.inspect} in input_router.rb" unless a && a == b
end

Dir.mktmpdir("window") do |tmp|
  exe = File.join(tmp, "window_test")
  ok = system("gcc", "-std=gnu11", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
              "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined",
              "-I#{ROOT}/components/fmrb_common/include", "-o", exe,
              File.join(__dir__, "main.c"), "#{ROOT}/main/app/fmrb_layout_geom.c")
  abort "window: build failed" unless ok
  system(exe) or abort "window: FAILED"
end
system("ruby", File.join(__dir__, "router_test.rb")) or abort "window: the router FAILED"
