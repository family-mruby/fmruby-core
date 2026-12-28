#!/usr/bin/env ruby
# Host test of the integer 3D of draw_mesh / draw_lines3d / project3d
# (doc/line_batch_3d L2, L3): components/fmrb_gfx/fmrb_gfx3d.c and the app
# boundary's bodies (main/app/fmrb_boundary_gfx3d.c), with draw_lines_raw
# and the drawer's area stood in (gfx3d_test.c). C, gcc, UBSan and ASan.
#
#   ruby test/gfx3d/run.rb        (or: rake gfx3d:test)

require "tmpdir"

ROOT = File.expand_path("../..", __dir__)

# The stand-in header's numbers are the real ones.
real = File.read(File.join(ROOT, "components/fmrb_msg/fmrb_gfx_msg.h"))
stub = File.read(File.join(__dir__, "stub/fmrb_gfx_msg.h"))
%w[FMRB_GFX_LINES_MAX FMRB_GFX_LINES_EACH_MAX FMRB_GFX_TRIANGLES_MAX FMRB_GFX_TRIANGLES_EACH_MAX].each do |name|
  want = real[/#define #{name}\s+(\d+)/, 1]
  have = stub[/#define #{name}\s+(\d+)/, 1]
  abort "gfx3d: stub/fmrb_gfx_msg.h has #{name} #{have}, the real header #{want}" unless want && want == have
end

Dir.mktmpdir("gfx3d") do |tmp|
  exe = File.join(tmp, "gfx3d_test")
  ok = system("gcc", "-std=gnu11", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
              "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined",
              "-I#{__dir__}/stub",
              "-I#{ROOT}/components/fmrb_gfx",
              "-I#{ROOT}/components/fmrb_common/include",
              "-o", exe,
              File.join(__dir__, "gfx3d_test.c"),
              "#{ROOT}/components/fmrb_gfx/fmrb_gfx3d.c",
              "#{ROOT}/main/app/fmrb_boundary_gfx3d.c")
  abort "gfx3d: build failed" unless ok
  system(exe) or abort "gfx3d: FAILED"
end
