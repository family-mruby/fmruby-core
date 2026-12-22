#!/usr/bin/env ruby
# Builds and runs the fmrb_reply test with the host cc under ASan
# (rake reply:test).

require "fileutils"

ROOT = File.expand_path("../..", __dir__)
DIR = File.join(ROOT, "test/reply")
OUT = File.join(DIR, "build")
FileUtils.mkdir_p(OUT)
# Copied so that their own #include "fmrb_rtos.h" finds the stub, not the
# header beside them.
FileUtils.cp([File.join(ROOT, "components/fmrb_common/include/fmrb_reply.h"),
              File.join(ROOT, "components/fmrb_common/src/fmrb_reply.c")], OUT)
bin = File.join(OUT, "reply_test")
system("gcc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-g", "-O1",
       "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
       "-I#{DIR}/stub", "-I#{OUT}", "#{DIR}/main.c", "#{OUT}/fmrb_reply.c",
       "-lpthread", "-o", bin) or exit 1
system(bin) or exit 1
