# mruby ABI defines shared by every CMake component that includes mruby
# headers (picoruby-esp32, main).
#
# MUST stay in sync with the rake side. The rake-side single source of truth is
# the build_config files (lib/upstream/family_mruby_linux.rb / family_mruby_esp32.rb /
# family_mruby_esp32p4.rb): ABI defines live there, BEFORE the gembox loads,
# because a define added from a gem's mrbgem.rake does not reach that gem's own
# sources (its compiler is cloned before the mrbgem.rake body runs) and would
# split the ABI inside libmruby itself. mruby-task's mrbgem.rake additionally
# injects MRB_USE_TASK_SCHEDULER build-wide.
#
# These macros change sizeof(mrb_state) and mrb_value (boxing, method/iv/const
# caches, task state). If the rake-built libmruby and a CMake-built source
# disagree on any of them, struct offsets shift and the VM is corrupted at
# runtime (e.g. the tick top-half writing mrb->task.switching 0x200 short of
# where libmruby has it). A boot-time guard in fmrb_app_init() compares
# sizeof(mrb_state) across the boundary and aborts on mismatch.

macro(fmrb_add_mruby_abi_defines)
  add_compile_definitions(
    MRB_INT64=1
    MRB_NO_BOXING
    MRB_UTF8_STRING
    MRB_USE_TASK_SCHEDULER
    MRB_TICK_UNIT=5
    MRB_TIMESLICE_TICK_COUNT=10
    # Remote debugger VM hook, enabled on every target. Adds two function
    # pointers to mrb_state; must match the rake side (family_mruby_linux.rb /
    # family_mruby_esp32.rb / family_mruby_esp32p4.rb). Keep all four in sync.
    # Cost when no debugger is attached is one NULL test per instruction fetch.
    MRB_USE_DEBUG_HOOK
  )
  # Measurement build only, opt in with FMRB_GC_PROFILE=1 rake build:<target>.
  # Adds the GC pause histograms to GC.stat (doc/midi/report/p6.md). It grows
  # mrb_gc and therefore mrb_state, so it must be set on both sides of the
  # boundary; the rake side (lib/upstream/family_mruby_*.rb) reads the same
  # environment variable, which the Rakefile passes into the container.
  if("$ENV{FMRB_GC_PROFILE}" STREQUAL "1")
    add_compile_definitions(MRB_GC_PROFILE MRB_GC_STATS)
  endif()
  # The builds whose libmruby carries mruby-checkpoint: the Linux simulation
  # (family_mruby_linux.rb), the P4 (family_mruby_esp32p4.rb, F6) and the S3
  # (family_mruby_esp32.rb, F6: doc/checkpoint/report/f6_s3.md), that is,
  # every build. MRB_VM_SAFEPOINT_HOOK is an ABI define (the
  # gem's hooks are fields of mrb_state). FMRB_HAVE_CHECKPOINT is not, but
  # it has to reach the same two components: main/ has the glue that moves an
  # app (app/fmrb_app_checkpoint.c) and picoruby-esp32 the HAL's tick state it
  # carries (task_hal.c).
  if(IDF_TARGET STREQUAL "linux" OR IDF_TARGET STREQUAL "esp32p4" OR IDF_TARGET STREQUAL "esp32s3")
    add_compile_definitions(MRB_VM_SAFEPOINT_HOOK FMRB_HAVE_CHECKPOINT)
  endif()
  # The profile: the baseline everywhere. The devices add the constrained
  # profile's hash size and a 64-entry method cache (upstream's
  # microcontroller values, lib/upstream/family_mruby_esp32{,p4}.rb); the
  # cache's size changes sizeof(mrb_state). The Linux simulation keeps
  # mruby's default cache (256 entries).
  add_compile_definitions(MRB_BASELINE_PROFILE=1)
  if(NOT IDF_TARGET STREQUAL "linux")
    add_compile_definitions(
      MRB_32BIT
      KHASH_INITIAL_SIZE=16
      MRB_METHOD_CACHE_SIZE=64
    )
  endif()
  # The S3's and the P4's mrb_ro_data_p (lib/upstream/mruby-ro-data-esp32/
  # ro_data.c, as lib/upstream/family_mruby_esp32.rb and
  # family_mruby_esp32p4.rb say). Not an ABI define, but the function's
  # declaration in mruby/value.h depends on it, so the two sides see the
  # same one.
  if(IDF_TARGET STREQUAL "esp32s3" OR IDF_TARGET STREQUAL "esp32p4")
    add_compile_definitions(MRB_USE_CUSTOM_RO_DATA_P MRB_LINK_TIME_RO_DATA_P)
  endif()
endmacro()
