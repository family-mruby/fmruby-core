#!/usr/bin/env ruby
# Builds and runs the fmrb_present_pace test with the host cc under ASan
# (rake present_pace:test).

require "fileutils"

ROOT = File.expand_path("../..", __dir__)
DIR = File.join(ROOT, "test/present_pace")
OUT = File.join(DIR, "build")
FileUtils.mkdir_p(OUT)
# Copied so that their own #include "fmrb_rtos.h" finds the stub, not the
# header beside them.
FileUtils.cp([File.join(ROOT, "components/fmrb_common/include/fmrb_present_pace.h"),
              File.join(ROOT, "components/fmrb_common/src/fmrb_present_pace.c")], OUT)
bin = File.join(OUT, "present_pace_test")
system("gcc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
       "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
       "-I#{DIR}/stub", "-I#{OUT}", "#{DIR}/main.c", "#{OUT}/fmrb_present_pace.c",
       "-lpthread", "-o", bin) or exit 1
system(bin) or exit 1
