# rakelib/setup.rake
# Source patching (mrbgem copy/replace/patch), icons, and target select.
# Part of the Rakefile split: shared constants, helper defs, and the
# docker command strings live in the top-level Rakefile, which Rake
# loads before every file in rakelib/.

# Every copy rake setup makes (into the picoruby submodule, its build
# configs, components/esp_littlefs and flash/) goes through these
# (tools/tree_sync.rb): a file is written only when its content differs, so
# an unchanged one keeps its time and ninja, the host mruby build and the
# checkpoint table do not rebuild what it feeds. With cp -rf every build
# recompiled ~50 C files and re-ran the CMake configure.
require_relative "../tools/tree_sync"

def setup_report(what, n)
  puts "setup: #{what} (#{n} file#{n == 1 ? '' : 's'} updated)" if n > 0
end

# dst becomes exactly src (a directory, or a { "rel" => source } map):
# what rm -rf dst + cp -r src dst did.
def setup_mirror(dst, src, keep: [])
  map = src.is_a?(Hash) ? src : { "" => src }
  setup_report(dst, FmrbTreeSync.mirror(dst, map, keep: keep))
end

# src's files laid over dst (cp -rf src/. dst/), nothing deleted.
def setup_overlay(src, dst)
  setup_report(dst, FmrbTreeSync.overlay(src, dst))
end

# One file; a dst ending in / is the directory it goes into (cp -f).
def setup_copy(src, dst)
  dst = File.join(dst, File.basename(src)) if dst.end_with?("/")
  setup_report(dst, FmrbTreeSync.file(src, dst))
end

# A diff from lib/upstream/patch applied inside an upstream checkout (git
# apply), for a small change to a file too large to carry a whole copy of.
# Does nothing when the tree already has it. A copy of what was applied is
# kept in tmp/applied_patches/, so when the diff itself is edited the old one
# is taken out of the tree first and the new one applied. Stops the build
# when it neither applies nor is applied (and no earlier copy can be taken
# out), so a submodule move that reshapes the code is noticed rather than
# built without the change.
def setup_patch(patch, dir)
  patch = File.expand_path(patch)
  # git apply below a checkout's top skips every path outside the directory
  # and reports success, which the check below would take for "applied".
  prefix = IO.popen(["git", "-C", dir, "rev-parse", "--show-prefix"], &:read).strip
  abort "setup: #{dir} is not the top of a checkout (#{patch})" unless prefix.empty? && $?.success?
  q = ->(file, *a) { system("git", "-C", dir, "apply", *a, file, out: File::NULL, err: File::NULL) }
  kept = File.join(__dir__, "..", "tmp", "applied_patches",
                   "#{dir.gsub(%r{[/.]+}, "_")}__#{File.basename(patch)}")
  keep = -> { FileUtils.mkdir_p(File.dirname(kept)); FileUtils.cp(patch, kept) }
  if q.call(patch, "--reverse", "--check")
    keep.call unless File.exist?(kept) && FileUtils.identical?(patch, kept)
    return
  end
  unless q.call(patch, "--check")
    old_ok = File.exist?(kept) && q.call(kept, "--reverse", "--check")
    abort "setup: #{patch} does not apply in #{dir}; refresh it against the submodule" unless old_ok
    q.call(kept, "--reverse") or abort "setup: taking the earlier #{File.basename(patch)} out of #{dir} failed"
    puts "setup: #{dir} (the earlier #{File.basename(patch)} taken out)"
    unless q.call(patch, "--check")
      q.call(kept) # put the earlier one back, so the tree is as it was
      abort "setup: #{patch} does not apply in #{dir}; refresh it against the submodule"
    end
  end
  q.call(patch) or abort "setup: git apply #{patch} failed in #{dir}"
  keep.call
  setup_report(dir, 1)
end

desc "Regenerate the icon PNGs from their .icon sources (shared and in the app folders)"
task :icons do
  # The .icon text files are the editable source; the PNGs beside them are what
  # the device actually loads (the display side decodes them, instead of the
  # launcher pushing pixels one GFX command at a time). Re-run after editing an
  # .icon and commit both. Every folder under flash/ that holds an .icon is
  # converted: usr/share/icon and the apps' own (an .app.toml's icon = ...).
  dirs = Dir.glob(File.join(ROOT_DIR, "flash", "**", "*.icon")).map { |f| File.dirname(f) }.uniq.sort
  dirs.each { |d| sh "ruby", File.join(ROOT_DIR, "tools", "gen_icon_png.rb"), d }
end

desc "Regenerate the game BGM .fmsq files from their .mml scores"
task :music do
  # The .mml is the score (the same file format FmrbMidi::MmlPlayer reads);
  # the .fmsq beside it is what a game hands to the audio task, which then
  # loops it without the app's help. Listed rather than globbed so a score
  # meant only for the MML player does not get a sequence it has no use for.
  # Re-run after editing a score and commit both.
  ["korobeiniki"].each do |name|
    sh "ruby tools/mml2fmsq.rb flash/usr/share/music/#{name}.mml"
  end
end

desc "Regenerate the shooter's sprite BMPs from their pixel art source"
task :sprites do
  # Same arrangement as :icons - the art lives in the generator, the BMPs it
  # writes are what the device loads (flash/usr/share/sprites/shooter, sent to
  # the graphics side by the app). Re-run after editing the art and commit the
  # regenerated files.
  sh "ruby tools/gen_shooter_sprites.rb"
end

desc "Build Setup (Patch files)"
task :setup do
  # The boundary glue first: the gem ports, Spinel's combined programs and the
  # Lua / MicroPython components all include what it writes (rakelib/boundary.rake).
  Rake::Task['boundary:gen'].invoke
  # WAMR for components/fmrb_wamr (P4, S3 and Linux; the other targets ignore it).
  Rake::Task['wamr:setup'].invoke
  mrbgem_path = "components/picoruby-esp32/picoruby/mrbgems"
  # ---------- Add ----------
  # const (must be copied first, as it's used by kernel and app)
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-const", "lib/gems/picoruby-fmrb-const"
  # log
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-log", "lib/gems/picoruby-fmrb-log"
  # msgpack (must be copied before app, as app depends on it)
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-msgpack", "lib/gems/picoruby-fmrb-msgpack"
  # kernel
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-kernel", "lib/gems/picoruby-fmrb-kernel"
  # app
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-app", "lib/gems/picoruby-fmrb-app"
  # editor-core (document model in C; depends on syntax-highlight, copied below)
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-editor-core", "lib/gems/picoruby-fmrb-editor-core"
  # ti (type inference engine for the editor). Unlike the gems above this one
  # is not ours: it comes from the pinned fork checkout (rake ti:setup), so the
  # copy source is PICORUBY_TI_DIR instead of lib/gems. Everything the firmware
  # does not need is dropped from the copy: .git, the unused lib/prism
  # submodule, the Go LSP server, the host tests, docs and the generator.
  ti_dir = picoruby_ti_dir!
  # Where the engine's working arena lives on the ESP32 targets. The engine
  # includes this by name (TI_ARENA_INCLUDE, set in the esp32 build configs)
  # and finds it because the gem puts its own src/ on the include path. It
  # rides in the same mirror; src/generated is left to picoruby_ti_gen_db.
  unused = %w[.git lib lsp host_test images example tidbgen]
  ti_map = (Dir.children(ti_dir) - unused).to_h { |e| [e, File.join(ti_dir, e)] }
  ti_map.delete("src")
  (Dir.children(File.join(ti_dir, "src")) - ["generated"]).each do |e|
    ti_map["src/#{e}"] = File.join(ti_dir, "src", e)
  end
  ti_map["src/ti_arena_esp32.h"] = "lib/upstream/ti_arena_esp32.h"
  setup_mirror "#{mrbgem_path}/picoruby-ti", ti_map, keep: ["src/generated"]
  # The type database is generated from OUR sig/*.rbs (the FMRB API), on the
  # host, into the copy only -- the docker build has no ruby for this.
  picoruby_ti_gen_db(ti_dir, "#{PICORUBY_TI_GEM_DIR}/src/generated", sig_dir: picoruby_ti_board_sig_dir!)
  # The other half of those comments becomes the editor's F1 help, under
  # flash/, so it is in place before the storage image is staged.
  picoruby_ti_gen_help
  # debug (on-device debugger API; depends on msgpack, copied above)
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-debug", "lib/gems/picoruby-fmrb-debug"
  # filesystem
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-filesystem", "lib/gems/picoruby-fmrb-filesystem"
  # io
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-io", "lib/gems/picoruby-fmrb-io"
  # syntax-highlight
  setup_mirror "#{mrbgem_path}/picoruby-syntax-highlight", "lib/gems/picoruby-syntax-highlight"
  # rx8900
  setup_mirror "#{mrbgem_path}/picoruby-rx8900", "lib/gems/picoruby-rx8900"
  # rx8130 (Tab5 RTC)
  setup_mirror "#{mrbgem_path}/picoruby-rx8130", "lib/gems/picoruby-rx8130"
  # bmi270 (Tab5 six-axis IMU)
  setup_mirror "#{mrbgem_path}/picoruby-bmi270", "lib/gems/picoruby-bmi270"
  # picorabbit
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-picorabbit", "lib/gems/picoruby-fmrb-picorabbit"
  # bmp332
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-bmp332", "lib/gems/picoruby-fmrb-bmp332"
  # fft (the four-engine FFT: doc/mic_spectrum). Its mrblib/fft_core.rb is also
  # what the Spinel backend compiles, copied into the Spinel source dir by
  # rake spinel:gen -- one file, both engines.
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-fft", "lib/gems/picoruby-fmrb-fft"
  # spinel-hello (minimal sample of "Spinel as a gem": doc/spinel_aot/
  # adding_a_spinel_gem.md). native/ and spinel/ ride along in the copy but are
  # not compiled from here (main compiles native/, rake spinel:gen the entry).
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-spinel-hello", "lib/gems/picoruby-fmrb-spinel-hello"
  # raycast (the raycaster's inner loop on both engines: doc/raycast_spinel).
  # Same shape as fft: mrblib/raycast_core.rb is what the Spinel backend
  # compiles too, staged by rake spinel:gen -- one file, both engines.
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-raycast", "lib/gems/picoruby-fmrb-raycast"
  # area512 (AREA512's widgets and dot images in C for the App Store's AREA512
  # layer: doc/area512_compat). ports/esp32 is compiled with the other ports.
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-area512", "lib/gems/picoruby-fmrb-area512"
  # native-lib (NativeLib: C libraries added later as gems, doc/native_lib)
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-native-lib", "lib/gems/picoruby-fmrb-native-lib"
  # camera (Camera, the Tab5's camera, doc/camera): only that board's build
  # takes it
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-camera", "lib/gems/picoruby-fmrb-camera"
  # stackchan (StackChan, the app's side of the robot's HTTP API,
  # doc/stackchan): only that board's build takes it
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-stackchan", "lib/gems/picoruby-fmrb-stackchan"
  # core-ext (the core methods the editor's type list has and the app VM did
  # not: doc/ai_app_dev D2c)
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-core-ext", "lib/gems/picoruby-fmrb-core-ext"
  # rack (the Web apps' server, doc/rack_server) and rack-lite (the small
  # Rack it runs when the real one is not on the board): the builds with
  # picoruby-socket take them (linux, native, esp32p4)
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-rack", "lib/gems/picoruby-fmrb-rack"
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-rack-lite", "lib/gems/picoruby-fmrb-rack-lite"
  # cruby-compat (what CRuby's libraries need of the VM: Set, StringIO,
  # StringScanner, Monitor ...; doc/rack_server N3). fmruby-web builds the
  # same gem from here (its FMRB_CORE_DIR).
  setup_mirror "#{mrbgem_path}/picoruby-cruby-compat", "lib/gems/picoruby-cruby-compat"
  # thread-io (Thread.current, Queue, Monitor where the build has no
  # mruby-task-thread, and the socket waits that let threads run; doc/
  # rack_server N14). The compat gem depends on it, so it sits beside it.
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-thread-io", "lib/gems/picoruby-fmrb-thread-io"
  # midi (imported from Midori; Ruby protocol layer only, see the gem's
  # FAMILY_MRUBY_PORT.md)
  setup_mirror "#{mrbgem_path}/picoruby-midi", "lib/gems/picoruby-midi"
  # midi-mml (the MML parser only, same import rule; the player is ours)
  setup_mirror "#{mrbgem_path}/picoruby-midi-mml", "lib/gems/picoruby-midi-mml"
  # fmrb-midi (APU transport; depends on midi and app, copied above)
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-midi", "lib/gems/picoruby-fmrb-midi"
  # hal-task-freertos (name-only gem: makes mruby-task drop its own task_hal
  # port so the FreeRTOS case-D port is used via CMake instead; see the gem's
  # mrbgem.rake and doc/work_picoruby_merge/instruct_d7_b1_tick.md sec 3.5)
  setup_mirror "#{mrbgem_path}/hal-task-freertos", "lib/upstream/hal-task-freertos"
  # hal-dir-fmrb (name-only gem: makes mruby-dir drop its flat "flash/" posix
  # port; the native build compiles lib/upstream/hal-esp32-dir/dir_hal.c against
  # the file HAL's resolver instead -- doc/linux_native/). mruby's
  # resolve_external_hal! wants the provider to export the header the port it
  # replaces exports (mruby-dir's include/dir_hal_features.h, which says which
  # of seek, tell and chroot the HAL has): it is hal-esp32-dir's, the HAL the
  # native build compiles, so it rides in this copy from there.
  setup_mirror "#{mrbgem_path}/hal-dir-fmrb",
               { "" => "lib/upstream/hal-dir-fmrb",
                 "include/dir_hal_features.h" => "lib/upstream/hal-esp32-dir/include/dir_hal_features.h" }
  # picoruby-asterism-zenoh (Asterism::Zenoh, the Zenoh client:
  # doc/ruby_asterism). Not ours to keep here: like picoruby-ti it comes from
  # a pinned checkout (rake asterism:setup, PICORUBY_ASTERISM_ZENOH_DIR
  # overrides), and only what an mruby build reads is copied (no .git, host
  # test, Rakefile or vendor/). The zenoh-pico sources the gem pins (rake
  # zenoh:setup) go under the copy's vendor/, where its mrbgem.rake looks for
  # them. Only the Linux and P4 builds link it (listed in
  # lib/upstream/family_mruby_linux.rb and family_mruby_esp32p4.rb). Like
  # every copy here, a file is written only when its content changed, so the
  # ~150 zenoh-pico objects are not rebuilt on every build. The copy under the
  # gem's former name (picoruby-zenoh) is removed.
  zz_dir = picoruby_asterism_zenoh_dir!
  zp_dir = zenoh_pico_dir!
  rm_rf "#{mrbgem_path}/picoruby-zenoh"
  # LICENSE-APACHE and NOTICE: the gem's zenoh-pico derived files and
  # zenoh-pico itself are used under Apache-2.0 (THIRD_PARTY_LICENSES.md).
  # mrblib/: the gem's Ruby half (0.4.0 on: keywords, deprecations).
  zz_map = {}
  %w[mrbgem.rake include src ports mrblib README.md LICENSE LICENSE-APACHE NOTICE].each do |entry|
    next if entry == "mrblib" && !File.directory?("#{zz_dir}/mrblib")
    zz_map[entry] = "#{zz_dir}/#{entry}"
  end
  %w[src include LICENSE NOTICE.md version.txt].each do |entry|
    zz_map["vendor/zenoh-pico/#{entry}"] = "#{zp_dir}/#{entry}"
  end
  setup_mirror "#{mrbgem_path}/picoruby-asterism-zenoh", zz_map
  # picoruby-asterism (Asterism, the object layer and the ROS 2 node over
  # Asterism::Zenoh; pure Ruby). From the pinned asterism checkout (rake
  # asterism:setup, ASTERISM_DIR overrides): the mrbgem is its mrbgem.rake
  # and mrblib/. Linked by the same builds as picoruby-asterism-zenoh.
  ast_dir = asterism_dir!
  setup_mirror "#{mrbgem_path}/picoruby-asterism",
               %w[mrbgem.rake mrblib README.md LICENSE].to_h { |e| [e, "#{ast_dir}/#{e}"] }
  # Family mruby's default Asterism node profile (V2.5): pure Ruby, listed
  # after picoruby-asterism by the builds that have it.
  setup_mirror "#{mrbgem_path}/picoruby-fmrb-asterism", "lib/gems/picoruby-fmrb-asterism"
  # The bundled ROS 2 message types, from the same checkout into the storage
  # tree (/usr/share/asterism/msgs on the device; the sim reads flash/
  # directly). Generated here and gitignored, like flash/help: the source is
  # the asterism repository. NOTICE and the Apache-2.0 text travel with them.
  setup_mirror ASTERISM_MSGS_DIR, "#{ast_dir}/data/msgs"
  # Asterism::Transfer, loaded at run time by the transfer app
  # (/usr/share/asterism/transfer/transfer.rb), from the same checkout.
  setup_mirror ASTERISM_TRANSFER_DIR, "#{ast_dir}/data/transfer"
  # mruby-checkpoint (doc/checkpoint): from the pinned checkout (rake
  # checkpoint:setup, MRUBY_CHECKPOINT_DIR overrides), only what an mruby
  # build reads -- no tools/ (the repository's own driver, whose absence also
  # keeps the gem from declaring an executable), tests or vendored mruby.
  # Linked by the Linux and native builds only (their build configs list it).
  ck_dir = mruby_checkpoint_dir!
  ck_map = %w[mrbgem.rake include src].to_h { |e| [e, "#{ck_dir}/mrbgems/mruby-checkpoint/#{e}"] }
  %w[README.md LICENSE].each { |e| ck_map[e] = "#{ck_dir}/#{e}" }
  setup_mirror "#{mrbgem_path}/mruby-checkpoint", ck_map
  # conf
  setup_copy "lib/upstream/family_mruby.gembox", "#{mrbgem_path}/"
  setup_copy "lib/upstream/family_mruby_linux.rb", "components/picoruby-esp32/picoruby/build_config/"
  setup_copy "lib/upstream/family_mruby_esp32.rb", "components/picoruby-esp32/picoruby/build_config/"
  setup_copy "lib/upstream/family_mruby_wasm.rb", "components/picoruby-esp32/picoruby/build_config/"

  # ---------- Patch ----------
  # Two kinds of change to upstream's files. A diff (setup_patch, git apply in
  # the checkout the file belongs to) for a change that touches a few places
  # of upstream's file: it stops the build when the submodule moves under it,
  # so an upstream fix is not dropped without notice. A whole-file copy
  # (setup_copy / setup_overlay) only where most of the file is ours or the
  # file is not upstream's; those must be refreshed by hand when the
  # submodule moves. The diffs touch different files, so their order does not
  # matter. doc/picoruby_sync/report/y8.md lists which is which and why.
  picoruby_dir = "components/picoruby-esp32/picoruby"
  mruby_dir = "#{mrbgem_path}/picoruby-mruby/lib/mruby"
  compiler_dir = "#{mrbgem_path}/mruby-compiler"

  # picoruby's build helper: src/version.c written only when it changes
  # (upstream writes it on every rake run, which put the presym scan, mrbc and
  # every gem_init.c of every libmruby out of date each time).
  setup_patch "lib/upstream/patch/picoruby-lib/build.patch", picoruby_dir

  # picoruby-machine: Family mruby's HAL. Only the files it changes are laid
  # over upstream's (it used to replace the whole gem, which would now delete
  # upstream's estalloc submodule, lib/estalloc). include/hal.h, mrbgem.rake,
  # mrblib/kernel.rb, the esp32 and posix ports and src/mruby/machine.c are
  # Family's HAL; src/mruby/alloc.c gives every VM its own estalloc heap (and
  # carries mrb_get_estalloc_stats/_usage and picorb_abi_mrb_state_size), and
  # lib/estalloc/estalloc.c keeps the usage figures (peak, failures) the
  # memory monitor shows. doc/picoruby_sync/report/y2a.md. Whole-file copies:
  # refresh them when the picoruby submodule moves.
  setup_overlay "lib/upstream/patch/picoruby-machine", "#{mrbgem_path}/picoruby-machine"

  # picoruby-mruby and the mruby submodule in it. Whole-file copies (the
  # overlay; refresh them when the submodules move): src/file_ext.c, and
  # mruby-task's two task_hal.c (the FreeRTOS top half of the case-D tick
  # split; ports/freertos is not upstream's). The rest are diffs
  # (lib/upstream/patch/mruby, each says what it changes):
  # - picoruby-mruby.patch: include/hal.h, and mrbgem.rake without mruby-io.
  # - mruby-core.patch: vm.c's self-supplied timeslice hook ("fmrb:
  #   self-supplied timeslice", doc/wasm/report/p2.md; nothing unless
  #   MRB_TASK_TICK_SELF_SUPPLY), and in mruby.h, vm.c and gc.c
  #   mruby-checkpoint's safe point hook, switch-request count and GC root
  #   hook (only with MRB_VM_SAFEPOINT_HOOK, "fmrb: checkpoint",
  #   doc/checkpoint/plan.md); gc.c defines GC.reset_stat in every build.
  # - mruby-task.patch: task.h, task.c (the tick split's bottom half),
  #   task_queue.c and gc.c, with the same checkpoint hooks.
  # - mruby-dir.patch: mrbgem.rake without upstream's mruby-io dependency
  #   (Dir.glob stays unusable, owner decision 2026-12-08) and the posix port
  #   through the file HAL ("flash/").
  # - mruby-presym.patch: presym.rb and scanning.h give `$!` a C name,
  #   MRB_OPSYM(errinfo), so an irep symbol table with `$!` stays const
  #   (doc/picoruby_sync/report/y3.md). Goes with mruby-compiler-cdump.patch;
  #   drop the two once upstream mruby names `$!` itself.
  # - mruby-lazy-gem-init.patch: mruby/mruby#8066, a gem with lazy_init is
  #   left out of mrb_open() and initialized by mrb_gem_init_by_name()
  #   (doc/lazy_gem_init/plan.md). Drop it once the submodule has the PR.
  # - mruby-lazy-define.patch: class.c, `class X`/`module X` in Object sets
  #   X up first when it is a name the program sets up on first use (a weak
  #   hook, picoruby-fmrb-app's lazy_mrblib.c; doc/lazy_gem_init/report/l4.md).
  # - mruby-string-sub.patch: string.rb, String#sub and #gsub with multi-byte
  #   text (byte offsets throughout). Drop it once upstream has it.
  setup_overlay "lib/upstream/patch/picoruby-mruby", "#{mrbgem_path}/picoruby-mruby"
  setup_patch "lib/upstream/patch/mruby/picoruby-mruby.patch", picoruby_dir
  setup_patch "lib/upstream/patch/mruby/mruby-core.patch", mruby_dir
  setup_patch "lib/upstream/patch/mruby/mruby-task.patch", mruby_dir
  setup_patch "lib/upstream/patch/mruby/mruby-dir.patch", mruby_dir
  setup_patch "lib/upstream/patch/mruby/mruby-presym.patch", mruby_dir
  setup_patch "lib/upstream/patch/mruby/mruby-lazy-gem-init.patch", mruby_dir
  setup_patch "lib/upstream/patch/mruby/mruby-lazy-define.patch", mruby_dir
  setup_patch "lib/upstream/patch/mruby/mruby-string-sub.patch", mruby_dir

  # littleFS: no component on the Linux target
  setup_patch "lib/upstream/patch/esp_littlefs/CMakeLists.patch", "components/esp_littlefs"

  # mruby-compiler (renamed upstream from mruby-compiler2; same repo).
  # compile.c: mrc_load_string_cxt gives up on a NULL parse root.
  setup_patch "lib/upstream/patch/compiler/mruby-compiler-compile.patch", compiler_dir
  # prism's allocator: per calling task instead of the mrb_state that last
  # opened a compile context (doc/editor_ti/report/p2.md), with upstream's
  # one-byte answer to a zero-size allocation (Prism 2): prism_xallocator.h
  # names the hooks, ccontext.c implements them.
  setup_patch "lib/upstream/patch/compiler/mruby-compiler-xallocator.patch", compiler_dir
  # cdump.c: mrbc -B emits the child-irep tables (`*_reps_N`) as
  # `const mrb_irep *const`, so every gem's mrblib lands in flash instead of
  # internal RAM (doc/iram_reduction/report/r1.md). It also writes `$!` as
  # MRB_OPSYM(errinfo) (with mruby-presym.patch above) and a `$` + identifier
  # global as MRB_GVSYM(name), so the symbol tables of irep that rescue,
  # ensure or read $stdout stay const (doc/picoruby_sync/report/y3.md); drop
  # those two branches once upstream has them.
  setup_patch "lib/upstream/patch/compiler/mruby-compiler-cdump.patch", compiler_dir
  # prism.c: parse_expression_infix kept out of line, or a 17 KB app overflows
  # its 16 KB task stack while being compiled (3.5.0; the patch file says why).
  setup_patch "lib/upstream/patch/compiler/prism-infix-noinline.patch", "#{compiler_dir}/lib/prism"
  # prism.c, regexp.c and codegen.c: source nested deeper than the compile
  # stack holds is a syntax error, not a stack overflow
  # (doc/reference/compile_stack.md)
  setup_patch "lib/upstream/patch/compiler/prism-stack-check.patch", "#{compiler_dir}/lib/prism"
  # It touches a template, and the builds make a file from a template only when
  # it is not there: take away the older ones.
  node_erb = "#{compiler_dir}/lib/prism/templates/src/node.c.erb"
  Dir["#{File.dirname(mrbgem_path)}/build/prism/src/node.c", "native/build*/**/prism/src/node.c"].each do |c|
    rm_f c if File.mtime(c) < File.mtime(node_erb)
  end
  setup_patch "lib/upstream/patch/compiler/mruby-compiler-stack-check.patch", compiler_dir
  # (codegen.c copy dropped: mruby-compiler 27a47f9 has the case/in fixes,
  # a2c72afb)

  # picoruby-require: mrbgem.rake, and the list of prebuilt gems as
  # `const char *const` (the template and its reader): read-only data, in
  # flash on ESP32, instead of a writable array of pointers in internal RAM
  # that grew by 4 bytes with every gem (doc/checkpoint F6).
  setup_patch "lib/upstream/patch/picoruby-require/picoruby-require.patch", picoruby_dir
  # picoruby-yaml: depends on picoruby-fmrb-io instead of upstream's IO gems
  # (the dependency list is ours, so a whole-file copy).
  setup_copy "lib/upstream/patch/picoruby-yaml/mrbgem.rake", "#{mrbgem_path}/picoruby-yaml/"
  # picoruby-sandbox: give the compile context (the Prism 2 parse arena and
  # constant pool) back right after a compile has interned the irep's
  # symbols, instead of when the GC sweeps the Sandbox. Every `require`
  # makes a Sandbox, so each one left its whole parse in the app's VM pool
  # until a collection: Services carried about 100 KB of it
  # (doc/picoruby_sync/report/y4e.md). Marked "fmrb: fix". Drop it once
  # upstream frees the context after compiling.
  setup_patch "lib/upstream/patch/picoruby-sandbox/picoruby-sandbox.patch", picoruby_dir

  # picoruby-i2c: add I2C#close method and I2C_release declaration, and a
  # message per cause when I2C.new fails
  setup_patch "lib/upstream/patch/picoruby-i2c/picoruby-i2c.patch", picoruby_dir

  # picoruby-gpio: ask the board's pin table before setting a pin up or
  # writing it (GPIO_claim), and raise when a read fails (doc/api_fixes F4)
  setup_patch "lib/upstream/patch/picoruby-gpio/picoruby-gpio.patch", picoruby_dir

  # picoruby-socket: esp32p4 (ESP-IDF) build support, no IO build of the
  # sockets (mruby-io), default socket timeouts, TLS via the ESP-IDF
  # certificate bundle (esp_crt_bundle). mrbgem.rake, src/mruby/socket.c and
  # ports/posix/ssl_socket.c (TLS calls retried when the tick signal
  # interrupts them, SIGPIPE held back around them) are a diff; the esp32 ports and ports/posix/tcp_socket.c
  # are mostly ours, whole-file copies to refresh when the submodule moves.
  setup_patch "lib/upstream/patch/picoruby-socket/picoruby-socket.patch", picoruby_dir
  # (src/mruby/ssl_socket.c copy dropped: upstream closes the TLS session at GC)
  setup_copy "lib/upstream/patch/picoruby-socket/ports/esp32/tcp_socket.c", "#{mrbgem_path}/picoruby-socket/ports/esp32/"
  setup_copy "lib/upstream/patch/picoruby-socket/ports/esp32/ssl_socket.c", "#{mrbgem_path}/picoruby-socket/ports/esp32/"
  # (tcp_server.c patch dropped: upstream's vm-threaded ports API fixed the alloc crash)
  setup_copy "lib/upstream/patch/picoruby-socket/ports/posix/tcp_socket.c", "#{mrbgem_path}/picoruby-socket/ports/posix/"

  # picoruby-random: seeds the default Random from the platform's random bytes
  # (a board's clock counts from boot, so time(NULL) repeats; y4d.md)
  setup_patch "lib/upstream/patch/picoruby-random/picoruby-random.patch", picoruby_dir

  # picoruby-mbedtls: skip bundled-library objects on esp32p4 (ESP-IDF provides mbedTLS)
  setup_patch "lib/upstream/patch/picoruby-mbedtls/picoruby-mbedtls.patch", picoruby_dir

  # picoruby-net-websocket client.rb: the handshake accepts any "HTTP/1.1 101" status line (not only
  # "Switching Protocols"), Host carries a non-default port, and #receive
  # re-polls every 30 ms instead of 100 ms.
  setup_patch "lib/upstream/patch/picoruby-net-websocket/picoruby-net-websocket.patch", picoruby_dir

  # picoruby-net-http: accept URI objects in get/get_response/post_form (CRuby
  # style); read headers and chunks with readpartial so a server that keeps
  # the connection open does not stall the response. Most of the client is
  # rewritten, so a whole-file copy: refresh it when the submodule moves.
  setup_copy "lib/upstream/patch/picoruby-net-http/mrblib/http_client.rb", "#{mrbgem_path}/picoruby-net-http/mrblib/"

  # (picoruby-json parse_float patch dropped: upstream fixed the decimal handling)

  # picoruby-json: upstream's json.rb (byte positions, no Regexp) with the
  # addresses in an example of a comment replaced by placeholders. A
  # whole-file copy on purpose: a diff would carry the addresses it removes.
  setup_copy "lib/upstream/patch/picoruby-json/mrblib/json.rb", "#{mrbgem_path}/picoruby-json/mrblib/"

  # mruby-task (case-D tick split): task.c (bottom-half, mruby-task.patch)
  # and the FreeRTOS ports/freertos/task_hal.c (top-half, the overlay) are
  # delivered with picoruby-mruby above. The mrbgem.rake patch is dropped:
  # upstream rewrote it to select ports via conf.ports/effective_ports, so
  # the old HAL-auto-load removal no longer applies (port wiring is done in
  # build_config instead).
end

namespace :set_target do
  desc "Linux target (dev/test)"
  task :linux => :setup do
    # In its own build directory with its own sdkconfig (LINUX_IDF_ARGS,
    # rakelib/build.rake), so the ESP32 build in build/ and the top-level
    # sdkconfig are left alone.
    sh "#{DOCKER_CMD} idf.py --preview #{LINUX_IDF_ARGS} set-target linux"
  end

  desc "Set ESP32 target (esp32s3 Retro / esp32p4 Modern)"
  task :esp32 => :setup do
    sh "#{DOCKER_CMD} idf.py set-target #{ESP_CHIP}"
  end
end
