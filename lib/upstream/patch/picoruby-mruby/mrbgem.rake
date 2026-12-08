MRuby::Gem::Specification.new('picoruby-mruby') do |spec|
  spec.license = ['MIT', 'Apache-2.0', 'BSD-3-Clause', 'BSD']
  spec.authors = 'HASUMI Hitoshi'
  spec.summary = 'mruby library'

  spec.add_conflict 'picoruby-mrubyc'

  # Use mruby-task gem instead of src/task.c
  # NOTE: src/task.c has been moved to deprecated/task.c.bak
  # family-mruby: upstream loads mruby-io on posix; we do NOT (picoruby-fmrb-io
  # provides IO and conflicts with mruby-io). The mruby-task HAL is provided by
  # its ports/freertos port (selected via conf.ports), not a hal-*-task gem.
  spec.add_dependency 'mruby-task', gemdir: "#{MRUBY_ROOT}/mrbgems/picoruby-mruby/lib/mruby/mrbgems/mruby-task"

  # Default to a 64-bit mrb_int without boxing unless the build config has
  # chosen both itself. The 32-bit targets pick MRB_INT32 with
  # MRB_WORD_BOXING, and mrbconf.h rejects MRB_INT64 beside a boxing on
  # a 32-bit build.
  unless build.cc.defines.any? { |d| d =~ /\AMRB_INT(32|64)\z/ }
    build.cc.defines << "MRB_INT64"
  end
  unless build.cc.defines.any? { |d| d =~ /\AMRB_(NO|WORD|NAN)_BOXING\z/ }
    build.cc.defines << "MRB_NO_BOXING"
  end
  build.cc.defines << "MRB_UTF8_STRING"

  # The profile and the method cache size change sizeof(mrb_state), so
  # they are build-wide defines.
  #
  # family-mruby: upstream's profiles (bcce62cb): the baseline profile
  # everywhere, and on a microcontroller build the constrained profile's
  # heap page and hash sizes with a 64-entry method cache. The ESP32 build
  # configs name the same three ABI defines themselves (a define added here
  # does not reach this gem's own sources), and
  # components/picoruby-esp32/mruby_abi_defines.cmake mirrors them. The
  # posix and wasm builds keep mruby's default cache of 256 entries.
  spec.build.defines << "MRB_BASELINE_PROFILE=1"
  unless spec.build.wasm? || spec.build.posix?
    spec.cc.defines << "MRB_HEAP_PAGE_SIZE=128"
    spec.build.defines << "KHASH_INITIAL_SIZE=16"
    unless build.cc.defines.any? { |d| d =~ /\AMRB_METHOD_CACHE_SIZE=/ }
      spec.build.defines << "MRB_METHOD_CACHE_SIZE=64"
    end
  end

  dir_for_enhanced_rule = "lib/mruby/src"
  Dir.glob(File.join(dir, "#{dir_for_enhanced_rule}/*.c")).each do |file|
    if build.cc.defines.include?("PICORB_ALLOC_ESTALLOC") && File.basename(file) == "allocf.c"
      next
    end
    obj = objfile(file.pathmap("#{build_dir}/#{dir_for_enhanced_rule}/%n"))
    build.libmruby_objs << obj
    file obj => [file] do |t|
      cc.run t.name, t.prerequisites.first
    end
  end
end
