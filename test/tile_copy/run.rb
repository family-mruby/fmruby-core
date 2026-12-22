#!/usr/bin/env ruby
# Builds and runs the fmrb_tile_copy.h test with the host cc under ASan
# (rake tile_copy:test).

require "fileutils"

ROOT = File.expand_path("../..", __dir__)
DIR = File.join(ROOT, "test/tile_copy")
OUT = File.join(DIR, "build")
FileUtils.mkdir_p(OUT)
bin = File.join(OUT, "tile_copy_test")
system("gcc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
       "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
       "-I#{ROOT}/components/fmrb_wire/include", "#{DIR}/main.c", "-o", bin) or exit 1
system(bin) or exit 1
