#!/usr/bin/env ruby
# Test of main/app/fmrb_compile_stack.c, the stack Ruby compiles on
# (doc/reference/compile_stack.md): made by the P4's gcc with stand-ins for
# FreeRTOS and run by qemu-riscv32-static. The bounds of the task and the lock
# go back after a compile and after an exception out of one, a kill waits for a
# compile, and a parse too deep for the task's own stack moves to the shared
# one. The switch of the S3 (Xtensa) is not run here.
#
#   ruby test/compile_stack/run.rb        (or: rake compile_stack:test)
#
# The gcc is riscv32-esp-elf-gcc on PATH, or the one in the docker image
# FMRB_BUILD_IMAGE. Skipped, saying so, without it or qemu.
require "fileutils"
require "open3"

ROOT = File.expand_path("../..", __dir__)
SOURCE = ARGV[0] || "#{ROOT}/main/app/fmrb_compile_stack.c"
WORK = "#{ROOT}/tmp/compile_stack"
THROW = "#{ROOT}/components/picoruby-esp32/picoruby/mrbgems/picoruby-mruby/lib/mruby/include/mruby/throw.h"
QEMU = "qemu-riscv32-static"
GCC = "riscv32-esp-elf-gcc"
IMAGE = ENV["FMRB_BUILD_IMAGE"]
found = ->(tool) { system("command -v #{tool} > /dev/null 2>&1") }

def skip(why)
  puts "compile_stack: skipped, #{why}"
  exit
end

skip("no #{QEMU}") unless found.(QEMU)
skip("no submodule") unless File.exist?(THROW)
local = found.(GCC)
skip("no #{GCC}, and no docker image to run it in") unless local || (IMAGE && system("docker", "image", "inspect", IMAGE, out: File::NULL, err: File::NULL))

FileUtils.rm_rf(WORK)
%w[freertos mruby].each { |d| FileUtils.mkdir_p("#{WORK}/#{d}") }
FileUtils.cp([SOURCE, "#{ROOT}/main/app/fmrb_compile_stack.h", "#{__dir__}/stack.c", "#{__dir__}/stub.h"], WORK)
FileUtils.cp(THROW, "#{WORK}/mruby/")
%w[freertos/FreeRTOS freertos/semphr freertos/task sdkconfig mruby fmrb_log fmrb_mem fmrb_attr].each do |h|
  File.write("#{WORK}/#{h}.h", "#include \"#{"../" if h.include?("/")}stub.h\"\n")
end
build = "#{GCC} -march=rv32imafc_zicsr_zifencei -mabi=ilp32f -std=gnu11 -Os -Wall -Wextra -Werror -I. " \
        "-nostartfiles -static -Wl,-e,_start #{File.basename(SOURCE)} stack.c -o stack.exe"
cmd = if local
        ["sh", "-c", build]
      else
        ["docker", "run", "--rm", "-u", "#{Process.uid}:#{Process.gid}", "-e", "HOME=/tmp", "-v", "#{WORK}:/work", "-w", "/work",
         "--entrypoint", "bash", IMAGE, "-c", ". $IDF_PATH/export.sh > /dev/null 2>&1; #{build}"]
      end
out, st = Open3.capture2e(*cmd, chdir: WORK)
abort "compile_stack: build failed\n#{out}" unless st.success?
out, st = Open3.capture2e("timeout", "20", QEMU, "#{WORK}/stack.exe")
puts out
abort "compile_stack: FAILED (#{st})" unless st.success? && out.lines.size > 10
puts "compile_stack: #{out.lines.size} checks passed"
