# rakelib/test.rake
# Test entry points: the native host suites, and the opt-in sim tier.
# Part of the Rakefile split: shared constants, helper defs, and the
# docker command strings live in the top-level Rakefile, which Rake
# loads before every file in rakelib/.

# ---- Tests -------------------------------------------------------------------
# Two tiers, kept apart on purpose:
#   * host tests (this `test` task) -- native g++/gcc/ruby/python, no docker,
#     no device. Fast; this is what CI runs and what to run after a code change.
#   * sim/integration -- the docker Linux build driven headless by
#     tools/dev_run_check.sh (+ fmrb_screenshot / fmrb_input). Heavier; run it
#     when a change could affect on-screen behaviour.
#
# Lints (spinel:doctor) are separate again: they need the Spinel compiler
# checkout and report style/inference issues, not pass/fail like these suites.
#
# The ROS 2 message type tests moved to the asterism repository with the
# code they test (rake asterism:test runs them on the pinned checkout); they
# live there with the code they test.
desc "Run all native host test suites (FmrbUI + FmrbText/HitAreas + FmrbToml + receive.toml + the remote shell + the app package (W6) + the kernel's msgpack + services + assoc + desktop icons + the HID Inspector's mouse detection + USB gamepad layouts and maps + Asterism link and table client + WAV + the sprite editor's PNG + NSF end of a song + tts + native backends + secret files + the StackChan API's rules + the debug server's TCP transport + saved Wi-Fi networks + CA bundle + mahjong screen overflow and voices + BMI270 and step detector + boot log reader and calibration + the browser CRT look's curve + the browser page's router pass + the kanji dictionary + the font partition image + the shared wire headers + no FmrbSystem call left on FmrbApp + both app bases against sig + the sig coverage tool + the F1 help files + the API fixes found while writing sig (File.path, JSON, MIDI) + File.read / write / readlines / foreach / gets + the core methods from sig and Integer#round(-n) + source nested too deeply for the compile stack + the switch to that stack + the compiler of mruby-pico-aot + C libraries added later (the tool and the loader) + an app's UART (ring, pins, the UART class) + the integer 3D of draw_mesh + files over serial (the board's protocol and the PC's tool) + maximizing a window (the layouts, the kernel's presses) + the ESP32 build option guard + picoruby-ti + BASIC + MicroPython)"
task :test => ["ui:test", "text:test", "toml:test", "receive_conf:test", "rshell:test", "app_package:test", "msgpack:test", "services:test", "assoc:test", "desktop_icons:test", "hid_inspector:test", "hid_gamepad:test", "file_copy:test", "reply:test", "present_pace:test", "window:test", "tile_copy:test", "asterism:link_test", "asterism:table_test", "wav:test", "png332:test", "nsf:test", "apu:test", "tts:test", "native:test",
               "secret:test", "remote_guard:test", "stackchan:test", "debug_tcp:test", "wificonf:test", "c6_link:test", "certs:test", "mahjong:overflow", "voice:test", "imu:test", "regress:boot:test", "webcrt:test", "web_pass:test", "kanji:test", "font_ja:test", "wire:check", "system:check", "boundary:check", "app_base:check", "sig:test", "api_fixes:test", "file_helpers:test", "core_ext:test", "compile_depth:test", "compile_stack:test", "pico_aot:test", "native_lib:test", "app_uart:test", "serial_fs:test", "lean_printf:test", "fmrb_mem:test", "gfx3d:test", "build_options:test", "ti:site:test", "ti:help:test", "ti:test", "basic:test", "micropython:smoke"]

namespace :web_pass do
  # The browser page's router pass (wasm/web/main.js): taken once at load with
  # the URL the link uses, the expired link that makes no connection, and what
  # the page says when the door refuses it, under node with a fake WebSocket.
  desc "Browser page's router pass: claim at load, expiry, refusal texts (node)"
  task :test do
    sh "node test/web_pass/claim_test.js"
  end
end

namespace :rshell do
  # The remote shell's machine side (main/ruby/default_app/transfer/rshell.rb,
  # doc/remote_shell): reading a line, folding paths, the secrets kept out,
  # the output in pieces, the completion and who is let in, under host Ruby.
  desc "Remote shell machine side: lines, paths, secrets, pieces, completion (host Ruby, no docker)"
  task :test do
    sh "ruby test/rshell/run.rb"
  end
end

namespace :api_fixes do
  # The Ruby halves of the API fixes found while writing sig/ (doc/api_fixes):
  # File.path, JSON::Digger#dig and backslash-u escapes, MIDI::Device#pitch_bend,
  # SmfPlayer's transpose and MmlPlayer#load_text, run under host Ruby.
  desc "API fixes found while writing sig: File.path, JSON, MIDI (host Ruby, no docker)"
  task :test do
    sh "ruby test/api_fixes/run.rb"
  end
end

namespace :file_helpers do
  # File.read, File.write, File.readlines, File.foreach and File#gets /
  # #each_line / #readlines (doc/file_helpers): the gem's Ruby over the host's
  # IO, every answer compared with CRuby's File.
  desc "File.read / write / readlines / foreach / gets against CRuby (host Ruby, no docker)"
  task :test do
    sh "ruby test/file_helpers/run.rb"
  end
end

namespace :core_ext do
  # The core methods the app VM got from the editor's type list and the
  # Integer#round backport (doc/ai_app_dev D2c), run in a small host mruby
  # built from the submodule's mruby with our overlay (tmp/core_ext; the first
  # run builds it, about 40 s, later ones only relink what changed).
  desc "Core methods from sig (Array#count, Hash#key, nil.to_i ...) and Integer#round(-n), in a host mruby"
  task :test do
    sh "ruby test/core_ext/run.rb"
  end
end

namespace :compile_depth do
  # Source nested deeper than the compile stack holds (doc/reference/
  # compile_stack.md): a syntax error with its line, never a stack overflow,
  # and nothing refused that fits. Prism and mruby-compiler from the submodule.
  desc "Deeply nested source on a small compile stack: syntax error, no overflow (gcc, no docker)"
  task :test do
    sh "ruby test/compile_depth/run.rb"
  end
end

namespace :compile_stack do
  # The switch itself (main/app/fmrb_compile_stack.c) as the P4's gcc makes it:
  # the lock and the task's stack bounds after an exception out of a compile, a
  # kill during one, and a parse on the task's own stack that is too deep.
  desc "The compile stack's switch, lock and bounds (riscv gcc in docker, qemu-riscv32-static; skipped without)"
  task :test do
    sh({ "FMRB_BUILD_IMAGE" => IMAGE }, "ruby test/compile_stack/run.rb")
  end
end

namespace :pico_aot do
  # The gem is a repository of its own and does not know where Prism is here
  paot = { "PAOT_BUILD" => "#{ROOT_DIR}/tmp/pico_aot/build",
           "PAOT_PRISM" => "#{ROOT_DIR}/components/picoruby-esp32/picoruby/mrbgems/mruby-compiler/lib/prism" }

  # The compiler of numeric Ruby methods (lib/gems/mruby-pico-aot,
  # doc/pico_aot): what it accepts and refuses, three existing programs and
  # random methods, each the same in generated C (gcc, ASan, UBSan), CRuby and
  # the host mruby that core_ext:test builds.
  desc "mruby-pico-aot compiler: generated C against CRuby and a host mruby (gcc, no docker)"
  task :test => "core_ext:test" do
    sh({ **paot,
         "PAOT_MRUBY" => "#{ROOT_DIR}/tmp/core_ext/build/bin/mruby",
         "PAOT_MRUBY_SRC" => "#{ROOT_DIR}/tmp/core_ext/src",
         "PAOT_IMAGE" => IMAGE },    # for the boards' machine code: its gcc, and qemu for the S3 (the P4's needs qemu-riscv32-static)
       "ruby lib/gems/mruby-pico-aot/test/run.rb")
    # The files an app requires: the firmware's side of it, with the P4's libmruby
    sh({ **paot, "FMRB_BUILD_IMAGE" => IMAGE }, "ruby test/pico_aot/run.rb")
  end

  desc "Machine code for the P4 (CPU=s3: the S3) from an app's marked methods: RB=x.app.rb [OUT=x.paot] [OWN=1: without gcc]"
  task :blob do
    sh({ **paot, "PAOT_IMAGE" => IMAGE },
       "ruby", "lib/gems/mruby-pico-aot/tools/paotblob", ENV.fetch("RB"), "--cpu", ENV["CPU"] || "p4", *("--own" if ENV["OWN"]), *(ENV["OUT"] ? ["-o", ENV["OUT"]] : []))
  end

  desc "Generated FFT against the one written by hand for the M0 probe (gcc)"
  task :speed do
    sh({ **paot, "PAOT_HAND" => "#{ROOT_DIR}/tools/pico_aot_poc" },
       "ruby lib/gems/mruby-pico-aot/test/run.rb speed")
  end
end

namespace :app_uart do
  # An app's UART (doc/app_uart): the receive ring and the pin table's UART
  # rule per board (C, gcc), the class UART over a stand-in for FmrbUart and
  # upstream picoruby-uart's test (host Ruby, no docker).
  desc "App UART: ring, pin table per board, the UART class (host, no docker)"
  task :test do
    sh "ruby test/app_uart/run.rb"
  end
end

namespace :serial_fs do
  # Files over the serial console (doc/archive/serial_fs): the board's protocol
  # (serial_fs_proto.c, gcc) under a pty, driven by tools/fmrb_serial_fs.rb,
  # on a clean line, a spoiling one and a speed that does not get through.
  desc "Files over serial: the board's protocol and the PC's tool through a pty (host, no docker)"
  task :test do
    sh "ruby test/serial_fs/run.rb"
  end
end

namespace :lean_printf do
  # The small-stack printf (doc/archive/lean_printf): fmrb_vsnprintf against the host
  # C library over a matrix of formats, values and buffer sizes (C, gcc).
  desc "Small-stack printf against the host libc (host, no docker)"
  task :test do
    sh "ruby test/lean_printf/run.rb"
  end
end

namespace :window do
  # Maximizing a window (doc/window_maximize): the rectangles, what is
  # remembered of a window and the button's place (C, gcc, UBSan and ASan),
  # and the kernel's presses on the button and the title (the real
  # input_router.rb, host Ruby).
  desc "Maximizing a window: layouts and the kernel's presses (host, no docker)"
  task :test do
    sh "ruby test/window/run.rb"
  end
end

namespace :gfx3d do
  # The integer 3D of draw_mesh / draw_lines3d / project3d (doc/line_batch_3d):
  # projection, the cuts at the near and far planes and the area, the counts
  # and the commands the lines go out in (C, gcc, UBSan and ASan).
  desc "Integer 3D of draw_mesh: projection, cuts, counts (host, no docker)"
  task :test do
    sh "ruby test/gfx3d/run.rb"
  end
end

namespace :fmrb_mem do
  # The pool handles of components/fmrb_mem (doc/editor_overflow): many pools
  # made and destroyed, handles never negative nor shared (C, gcc, ASan).
  desc "Pool handles of fmrb_mem under churn (host, no docker)"
  task :test do
    sh "ruby test/fmrb_mem/run.rb"
  end
end

namespace :build_options do
  # The guard that stops an ESP32 build or flash whose options differ from
  # the ones build/ was made with (rakelib/build_options.rb), on made-up
  # build directories (host Ruby, no docker).
  desc "ESP32 build option guard tests (host Ruby, no docker)"
  task :test do
    sh "ruby test/build_options/run.rb"
  end
end

namespace :imu do
  # The BMI270 driver against a fake device, and the step sensor app's step
  # detector against synthetic walking and still data (host Ruby, no docker).
  desc "BMI270 driver and step detector tests (host Ruby, no docker)"
  task :test do
    sh "ruby tools/imu/test/verify.rb"
    sh "ruby tools/imu/test/step_detector_test.rb"
  end
end

namespace :ui do
  # FmrbUI is pure Ruby over a few FmrbGfx calls, so the real mrblib file runs
  # under host Ruby against a recording stand-in. Cheapest tier there is: no
  # docker, no firmware, no device. Run it after touching fmrb-ui.rb.
  desc "FmrbUI widget tests (host Ruby, no docker)"
  task :test do
    sh "ruby test/fmrb_ui/run.rb"
  end
end

namespace :text do
  # FmrbText (fit a text into a width, wrap it in two lines), draw_button and
  # FmrbUI::HitAreas (click targets) with the real fmrb-gfx.rb metrics, against the helpers
  # the game apps had before (doc/archive/app_refactor R5). Run it after touching
  # mrblib/fmrb-text.rb, HitAreas in fmrb-ui.rb or FONT_METRICS.
  desc "FmrbText, draw_button and FmrbUI::HitAreas tests (host Ruby, no docker)"
  task :test do
    sh "ruby test/fmrb_text/run.rb"
  end
end

namespace :toml do
  # FmrbToml: the shipped Ruby half with the C half played by tomlc99 and the
  # firmware's own walk (toml_walk.c) built with the host cc. Run it after
  # touching mrblib/fmrb-toml.rb or ports/esp32/toml_walk.c.
  desc "FmrbToml read/update tests (host Ruby + cc, no docker)"
  task :test do
    sh "ruby test/toml/run.rb"
  end
end

namespace :receive_conf do
  # receive.toml (doc/asterism_file_transfer T7): where it is read from, the
  # switch, the changes the Receiving app and areceive make, and the
  # kernel's own reader of the switch agreeing with FmrbReceiveConf. Run it
  # after touching flash/usr/share/transfer/receive_conf.rb or the kernel's
  # receiving_enabled?.
  desc "receive.toml tests: FmrbReceiveConf and the kernel's switch (host Ruby + cc, no docker)"
  task :test do
    sh "ruby test/receive_conf/run.rb"
  end
end

namespace :app_package do
  # An app's package for installing it over Asterism (doc/wasm_apps W6):
  # main/ruby/default_app/transfer/app_package.rb on the host.
  desc "App package tests: pack, unpack, check and place an app for /app/usr (host Ruby + cc, no docker)"
  # The transfer code it loads is the pinned asterism checkout (public over
  # https, so CI fetches it here too; the Zenoh gem asterism:setup also
  # fetches is not needed).
  task :test do
    if ASTERISM_DIR == ASTERISM_VENDOR_DIR
      fetch_pinned_checkout("asterism", asterism_pin, ASTERISM_VENDOR_DIR)
    end
    sh "ruby test/app_package/run.rb"
  end
end

namespace :msgpack do
  # The kernel's msgpack (main/ruby/spinel/msgpack_pure.rb) at
  # every integer width and boundary: on CRuby as a 64-bit and a 32-bit
  # machine, and compiled by Spinel as a 64-bit and a cc -m32 program when the
  # compiler is there (doc/asterism_file_transfer/report/t8d.md). Run it
  # after touching msgpack_pure.rb.
  desc "Kernel msgpack integer widths, CRuby and Spinel 64/32-bit (host, no docker)"
  task :test do
    sh "ruby test/msgpack/run.rb"
  end
end

namespace :services do
  # The service host's rules -- the toml subset, the system/user merge, the
  # error budget, the sleep calculation -- are plain Ruby with no files,
  # messages or clock in them, so registry.rb runs here as it ships. Run it
  # after touching main/ruby/default_app/services/.
  desc "Service host rule tests (host Ruby, no docker)"
  task :test do
    sh "ruby test/services/run.rb"
  end
end

namespace :assoc do
  # The file association table (doc/user_extension/assoc). Its resolution is
  # plain Ruby over Strings, so the gem file runs here with its two file reads
  # replaced. Run it after touching mrblib/fmrb-assoc.rb.
  desc "File association tests (host Ruby, no docker)"
  task :test do
    sh "ruby test/assoc/run.rb mruby"
    sh "ruby test/assoc/run.rb spinel"
  end
end

namespace :desktop_icons do
  # The desktop's icon list: /home/desktop.toml (apps and hidden) merged with
  # the default set (doc/linux_native L15b). The shipped mixin runs under host
  # Ruby with its two paths in a scratch directory. Run it after touching
  # system_desktop/desktop_icons.rb.
  desc "Desktop icon list tests (host Ruby, no docker)"
  task :test do
    sh "ruby test/desktop_icons/run.rb"
  end
end

namespace :hid_inspector do
  # Where the HID Inspector finds X, Y, the buttons and the wheel in made-up
  # reports of the formats mice use, and the entry it writes. Run it after
  # touching main/ruby/default_app/inspector/.
  desc "HID Inspector mouse detection and entry tests (host Ruby, no docker)"
  task :test do
    sh "ruby test/hid_inspector/run.rb"
  end
end

namespace :hid_gamepad do
  # A USB gamepad's layout from its report descriptor, reading its reports, and
  # the [[gamepad_map]] tables. Run it after touching hid_gamepad.c or
  # hid_device_config.c of main/drivers/usb/.
  desc "USB gamepad layouts, reports and maps (gcc, no docker)"
  task :test do
    sh "ruby test/hid_gamepad/run.rb"
  end
end

namespace :file_copy do
  # The File Manager's paste of files and folders (system_desktop/file_copy.rb)
  # on a scratch directory under host Ruby.
  desc "File Manager copy and paste tests (host Ruby, no docker)"
  task :test do
    sh "ruby test/file_copy/run.rb"
  end
end

namespace :tile_copy do
  # What both display sides draw a tile with
  # (components/fmrb_wire/include/fmrb_tile_copy.h).
  desc "Tiles copied row by row: fmrb_tile_copy against the plain loop (C, gcc, ASan)"
  task :test do
    sh "ruby test/tile_copy/run.rb"
  end
end

namespace :present_pace do
  # An app's present sleeping while the display side is behind
  # (components/fmrb_common/src/fmrb_present_pace.c, doc/present_pacing).
  desc "Presents paced by the display side: fmrb_present_pace under threads (C, gcc, ASan)"
  task :test do
    sh "ruby test/present_pace/run.rb"
  end
end

namespace :reply do
  # An answer that comes after its waiter has given up
  # (components/fmrb_common/src/fmrb_reply.c): many of both at the same moment,
  # under ASan, where a write to a freed block or a leak stops the test.
  desc "Late answers: fmrb_reply under threads (C, gcc, ASan)"
  task :test do
    sh "ruby test/reply/run.rb"
  end
end

namespace :wav do
  # play_wav's header reader and resampler (components/fmrb_audio/fmrb_wav.c).
  # Both are pure functions over buffers, so they build with the host cc and
  # run without docker or a device -- which is what makes "the pitch survives
  # the rate conversion" checkable before anything is flashed. The file is
  # duplicated in fmruby-graphics-audio byte for byte, so this covers both
  # backends. Run it after touching fmrb_wav.c or tools/gen_sine_wav.rb.
  WAV_TEST_DIR   = "test/wav"
  WAV_TEST_BUILD = "#{WAV_TEST_DIR}/build"
  WAV_RUNNER_BIN = "#{WAV_TEST_BUILD}/wav_test"
  WAV_SRC_DIR    = "components/fmrb_audio"
  WAV_CFLAGS     = "-std=c11 -O1 -g -Wall -Wextra -Werror"

  desc "Build the host WAV test runner (cc, no docker)"
  task :runner do
    cc = ENV["CC"] || "cc"
    abort "#{cc} not found (install a C compiler or set CC)" unless system("which #{cc} > /dev/null 2>&1")
    mkdir_p WAV_TEST_BUILD
    sh "#{cc} #{WAV_CFLAGS} -I #{WAV_SRC_DIR} " \
       "#{WAV_SRC_DIR}/fmrb_wav.c #{WAV_TEST_DIR}/main.c -lm -o #{WAV_RUNNER_BIN}"
  end

  desc "WAV parse/resample tests (host cc, no docker)"
  task :test => :runner do
    # The shipped tones are checked too, so a regenerated pair that stopped
    # being PCM 16-bit mono fails here rather than on the device.
    # And the bundled voices (IMA-ADPCM): decoded by the firmware's stream and
    # by tools/ima_adpcm.rb, which must agree sample for sample.
    voices = "flash/usr/share/sounds/voice/mahjong/default"
    ref = "#{WAV_TEST_BUILD}/voices"
    mkdir_p ref, verbose: false
    ruby "-r./tools/ima_adpcm", "-e", "Dir['#{voices}/*.wav'].each { |f| " \
         "File.binwrite(File.join('#{ref}', File.basename(f, '.wav') + '.raw'), " \
         "ImaAdpcm.decode(File.binread(f)).pack('s<*')) }", verbose: false
    sh "#{WAV_RUNNER_BIN} flash/usr/share/sounds #{voices} #{ref}"
  end

  desc "Remove the host WAV test build"
  task :clean do
    rm_rf WAV_TEST_BUILD
  end
end

namespace :png332 do
  # The sprite editor's PNG reader and writer (picoruby-fmrb-bmp332's
  # ports/esp32/png332.c, BMP332.load / BMP332.save) and BMP332.info /
  # to_png's C (picture332.c): pure C over buffers, so it builds with the
  # host cc. Every PNG in flash/ must read as
  # tools/rgb332_png.rb reads it, and what the C writer writes must read back
  # the same in Ruby with the same header and palette as Rgb332Png.encode.
  PNG332_TEST_DIR   = "test/png332"
  PNG332_TEST_BUILD = "#{PNG332_TEST_DIR}/build"
  PNG332_RUNNER_BIN = "#{PNG332_TEST_BUILD}/png332_test"
  PNG332_PNGLE_BIN  = "#{PNG332_TEST_BUILD}/png332_pngle_test"
  PNG332_DATA_BIN   = "#{PNG332_TEST_BUILD}/png_data_test"
  PNG332_GEM_DIR    = "lib/gems/picoruby-fmrb-bmp332"
  PNG332_CFLAGS     = "-std=c11 -O1 -g -Wall -Wextra -Werror"
  # The display sides' reader (fmrb_png332_pngle.h) runs LovyanGFX's pngle:
  # the copy the native and browser builds compile, built as it is there.
  PNG332_LGFX_DIR   = "hosted/vendor/m5gfx/src"

  desc "Build the host PNG332 test runner (cc, no docker)"
  # hosted:m5gfx fetches LovyanGFX when the checkout does not have it yet (CI's
  # host test job starts without it).
  task :runner => ["hosted:m5gfx"] do
    cc = ENV["CC"] || "cc"
    abort "#{cc} not found (install a C compiler or set CC)" unless system("which #{cc} > /dev/null 2>&1")
    mkdir_p PNG332_TEST_BUILD
    sh "#{cc} #{PNG332_CFLAGS} -I #{PNG332_GEM_DIR}/include " \
       "#{PNG332_GEM_DIR}/ports/esp32/png332.c #{PNG332_GEM_DIR}/ports/esp32/picture332.c " \
       "#{PNG332_GEM_DIR}/src/fmrb_bmp332.c #{PNG332_TEST_DIR}/main.c -o #{PNG332_RUNNER_BIN}"
    lgfx = "#{PNG332_LGFX_DIR}/lgfx/utility"
    %w[lgfx_pngle lgfx_miniz].each do |f|
      sh "#{cc} -std=c11 -O1 -g -w -c #{lgfx}/#{f}.c -o #{PNG332_TEST_BUILD}/#{f}.o"
    end
    sh "#{cc} #{PNG332_CFLAGS} -I #{PNG332_GEM_DIR}/include -I #{PNG332_LGFX_DIR} " \
       "#{PNG332_TEST_DIR}/pngle.c #{PNG332_TEST_BUILD}/lgfx_pngle.o #{PNG332_TEST_BUILD}/lgfx_miniz.o " \
       "-o #{PNG332_PNGLE_BIN}"
    # drawPng's bytes of a broken file (fmrb_png_data.hpp) over LovyanGFX's own
    # reader; ASan sees a read outside them
    cxx = ENV["CXX"] || "c++"
    sh "#{cxx} -std=c++17 -O1 -g -Wall -fsanitize=address -I #{PNG332_GEM_DIR}/include " \
       "-isystem #{PNG332_LGFX_DIR} #{PNG332_TEST_DIR}/png_data.cpp " \
       "#{PNG332_TEST_BUILD}/lgfx_pngle.o #{PNG332_TEST_BUILD}/lgfx_miniz.o -o #{PNG332_DATA_BIN}"
  end

  desc "Sprite editor PNG read/write tests (host cc + Ruby, no docker)"
  task :test => :runner do
    ruby "#{PNG332_TEST_DIR}/run.rb #{PNG332_RUNNER_BIN} #{PNG332_TEST_BUILD} #{PNG332_PNGLE_BIN}"
    sh PNG332_DATA_BIN
  end

  desc "Remove the host PNG332 test build"
  task :clean do
    rm_rf PNG332_TEST_BUILD
  end
end

namespace :nsf do
  # The NSF player's end of a song (components/apu_emu/src/nsf_player.c,
  # doc/nsf_player_v2): silence, the loop finder and the time limit against
  # synthetic frame streams. The file is the same in fmruby-graphics-audio,
  # so this covers both backends. To see what it does with real songs, run
  # tools/nsf_end_probe.rb over NSF files.
  NSF_TEST_DIR   = "test/nsf_end"
  NSF_TEST_BUILD = "#{NSF_TEST_DIR}/build"
  NSF_RUNNER_BIN = "#{NSF_TEST_BUILD}/nsf_end_test"
  NSF_CFLAGS     = "-std=c11 -O1 -g -Wall -Wextra -Werror"

  desc "Build the host NSF end-of-song test runner (cc, no docker)"
  task :runner do
    cc = ENV["CC"] || "cc"
    abort "#{cc} not found (install a C compiler or set CC)" unless system("which #{cc} > /dev/null 2>&1")
    mkdir_p NSF_TEST_BUILD
    sh "#{cc} #{NSF_CFLAGS} -I components/apu_emu/include #{NSF_TEST_DIR}/main.c -o #{NSF_RUNNER_BIN}"
  end

  desc "NSF end-of-song tests: silence, loops, the time limit (host cc, no docker)"
  task :test => :runner do
    sh NSF_RUNNER_BIN
  end

  desc "Remove the host NSF test build"
  task :clean do
    rm_rf NSF_TEST_BUILD
  end
end

namespace :apu do
  # Holding the song on MAIN (FmrbAudio#pause / #resume) against the real APU:
  # what comes after the hold is sample for sample what would have come.
  APU_TEST_DIR   = "test/apu_hold"
  APU_TEST_BUILD = "#{APU_TEST_DIR}/build"
  APU_RUNNER_BIN = "#{APU_TEST_BUILD}/apu_hold_test"

  desc "Song pause/resume tests on the real APU (host cc, no docker)"
  task :test do
    cc = ENV["CC"] || "cc"
    abort "#{cc} not found (install a C compiler or set CC)" unless system("which #{cc} > /dev/null 2>&1")
    mkdir_p APU_TEST_BUILD
    # -w: the vendored APU core is not warning-clean.
    sh "#{cc} -O2 -w -DFMRB_PLATFORM_HOSTED -I tools/mahjong_sounds/stub -I components/fmrb_common/include " \
       "-I components/apu_emu/include -I components/apu_emu/src -I components/apu_emu/src/nofrendo " \
       "#{APU_TEST_DIR}/main.c components/apu_emu/src/apu_if_p4.c components/apu_emu/src/nofrendo/nes_apu.c " \
       "-lm -o #{APU_RUNNER_BIN}"
    sh APU_RUNNER_BIN
  end

  desc "Remove the host APU test build"
  task :clean do
    rm_rf APU_TEST_BUILD
  end
end

namespace :secret do
  # Which files the BLE console and devctl may read, write, delete and rename
  # (main/kernel/fmrb_secret_path.c: the WiFi password and the Asterism keys,
  # and the settings window, doc/ruby_asterism/report/cf2.md). Pure C over
  # strings, so it builds with the host cc. Run it after touching that file.
  SECRET_TEST_DIR   = "test/secret_path"
  SECRET_TEST_BUILD = "#{SECRET_TEST_DIR}/build"
  SECRET_RUNNER_BIN = "#{SECRET_TEST_BUILD}/secret_path_test"

  desc "Secret-file rule tests (host cc, no docker)"
  task :test do
    cc = ENV["CC"] || "cc"
    abort "#{cc} not found (install a C compiler or set CC)" unless system("which #{cc} > /dev/null 2>&1")
    mkdir_p SECRET_TEST_BUILD
    sh "#{cc} -std=c11 -O1 -g -Wall -Wextra -Werror -I main/kernel " \
       "main/kernel/fmrb_secret_path.c #{SECRET_TEST_DIR}/main.c -o #{SECRET_RUNNER_BIN}"
    sh SECRET_RUNNER_BIN
  end
end

namespace :stackchan do
  # The StackChan's HTTP API without the hardware (main/drivers/stackchan/
  # stackchan_rules.c, doc/stackchan/plan.md 4.3-4.4): the Bearer token, the
  # request handed to the app and late answers, when the board restarts itself
  # and how often in a row; the head's range, speeds and frames
  # (stackchan_motion.c); the LEDs' registers and pace (stackchan_led.c); what a
  # picture file is and a text fit to draw (stackchan_picture.c); a sound's
  # samples, volume and mouth (stackchan_voice.c); the touch zones and their
  # events (stackchan_events.c), a recording's samples (stackchan_ear.c) and the
  # camera's JPEG encoder (stackchan_jpeg.c). Pure C, so it builds with
  # the host cc. Then the face app on the Asterism network (asterism_test.rb,
  # host Ruby on the stand-ins of tools/regress).
  SC_TEST_DIR = "test/stackchan"

  desc "StackChan rules: token, one request in flight, restarts, the head's range and speeds, LEDs, pictures, texts, sounds, touch, recordings, the JPEG encoder; the app on Asterism (host cc and ruby, no docker)"
  task :test do
    cc = ENV["CC"] || "cc"
    abort "#{cc} not found (install a C compiler or set CC)" unless system("which #{cc} > /dev/null 2>&1")
    mkdir_p "#{SC_TEST_DIR}/build"
    sh "#{cc} -std=c11 -O1 -g -Wall -Wextra -Werror -I main/drivers/stackchan -I components/fmrb_audio " \
       "main/drivers/stackchan/stackchan_rules.c main/drivers/stackchan/stackchan_motion.c " \
       "main/drivers/stackchan/stackchan_led.c main/drivers/stackchan/stackchan_picture.c " \
       "main/drivers/stackchan/stackchan_voice.c main/drivers/stackchan/stackchan_events.c " \
       "main/drivers/stackchan/stackchan_ear.c main/drivers/stackchan/stackchan_jpeg.c " \
       "components/fmrb_audio/fmrb_wav.c #{SC_TEST_DIR}/main.c #{SC_TEST_DIR}/sense.c " \
       "#{SC_TEST_DIR}/motion.c #{SC_TEST_DIR}/show.c #{SC_TEST_DIR}/sound.c -lm -o #{SC_TEST_DIR}/build/stackchan_test"
    sh "#{SC_TEST_DIR}/build/stackchan_test"
    sh "ruby #{SC_TEST_DIR}/asterism_test.rb"
  end
end

namespace :remote_guard do
  # The release build's WiFi remote control guard (main/kernel/
  # fmrb_remote_guard.c, doc/remote_guard G1-G2): the switch kept across
  # restarts, pairing only while "Pair a PC" is open, the tokens' hashes kept
  # for several PCs, revoking them and cutting connections, and where a paired
  # PC may write. Pure C with a fake store and a small SHA-256 (sha256.c), so
  # it builds with the host cc.
  RGUARD_TEST_DIR   = "test/remote_guard"
  RGUARD_TEST_BUILD = "#{RGUARD_TEST_DIR}/build"
  RGUARD_RUNNER_BIN = "#{RGUARD_TEST_BUILD}/remote_guard_test"

  desc "Remote control guard tests: pairing, tokens, write rule (host cc, no docker)"
  task :test do
    cc = ENV["CC"] || "cc"
    abort "#{cc} not found (install a C compiler or set CC)" unless system("which #{cc} > /dev/null 2>&1")
    mkdir_p RGUARD_TEST_BUILD
    sh "#{cc} -std=c11 -O1 -g -Wall -Wextra -Werror -DFMRB_RGUARD_HOST_TEST -I main/kernel " \
       "main/kernel/fmrb_remote_guard.c #{RGUARD_TEST_DIR}/main.c #{RGUARD_TEST_DIR}/sha256.c " \
       "-o #{RGUARD_RUNNER_BIN}"
    sh RGUARD_RUNNER_BIN
  end
end

namespace :debug_tcp do
  # The remote debugger's TCP transport (main/drivers/debug/
  # fmrb_debug_transport_tcp.c; the simulation and the native program listen
  # with it): a client that closes and a next one that connects before the
  # transport polls again (a tool's ps, then its kill) is let in, after the
  # old session is reported down; a second client while one is there is
  # turned away. Pure C over loopback sockets, so it builds with the host cc.
  DEBUG_TCP_TEST_BUILD = "test/debug_tcp/build"

  desc "Debug server TCP transport: reconnect at once, one session (host cc, no docker)"
  task :test do
    cc = ENV["CC"] || "cc"
    abort "#{cc} not found (install a C compiler or set CC)" unless system("which #{cc} > /dev/null 2>&1")
    mkdir_p DEBUG_TCP_TEST_BUILD
    bin = "#{DEBUG_TCP_TEST_BUILD}/debug_tcp_test"
    sh "#{cc} -std=gnu11 -O1 -g -Wall -Wextra -Werror -DFMRB_PLATFORM_NATIVE -I test/native/stub " \
       "-I components/fmrb_common/include -I main/drivers/debug -I components/msgpack-esp32/msgpack-c/include " \
       "main/drivers/debug/fmrb_debug_transport_tcp.c test/debug_tcp/main.c -o #{bin}"
    sh bin
  end
end

namespace :wificonf do
  # The saved Wi-Fi networks (main/drivers/wifi/wifi_conf.c, doc/wifi_settings):
  # wifi.toml's old one-network form and the [[networks]] list, add and forget
  # with the limit, and the written text read back. Pure C over tomlc99, so it
  # builds with the host cc. Run it after touching wifi_conf.c.
  WIFICONF_TEST_DIR   = "test/wifi_conf"
  WIFICONF_TEST_BUILD = "#{WIFICONF_TEST_DIR}/build"
  WIFICONF_RUNNER_BIN = "#{WIFICONF_TEST_BUILD}/wifi_conf_test"

  desc "Saved Wi-Fi network tests (host cc, no docker)"
  task :test do
    cc = ENV["CC"] || "cc"
    abort "#{cc} not found (install a C compiler or set CC)" unless system("which #{cc} > /dev/null 2>&1")
    mkdir_p WIFICONF_TEST_BUILD
    sh "#{cc} -std=c11 -O1 -g -Wall -Wextra -Werror -D_POSIX_C_SOURCE=200809L " \
       "-I main/drivers/wifi -I components/toml_parser/tomlc99 " \
       "main/drivers/wifi/wifi_conf.c components/toml_parser/tomlc99/toml.c " \
       "#{WIFICONF_TEST_DIR}/main.c -o #{WIFICONF_RUNNER_BIN}"
    sh WIFICONF_RUNNER_BIN
  end
end

namespace :c6_link do
  # Whether the ESP32-C6 beside a P4 fits the firmware, and what the user is
  # told (main/drivers/wifi/c6_judge.c, doc/wifi_latency): every row of the
  # table, built with the host cc. Run it after touching c6_judge.c. And which
  # files the C6 may be given as its firmware, where they are looked for, when
  # the storage's is removed and how the C6 comes to boot what it was sent
  # (c6_image.c, c6_file.c, c6_switch.c, doc/c6_update).
  desc "The rules for a C6 whose version does not fit (host cc, no docker)"
  task :test do
    cc = ENV["CC"] || "cc"
    abort "#{cc} not found (install a C compiler or set CC)" unless system("which #{cc} > /dev/null 2>&1")
    mkdir_p "test/c6_link/build"
    sh "#{cc} -std=c11 -O1 -g -Wall -Wextra -Werror -I main/drivers/wifi " \
       "main/drivers/wifi/c6_judge.c test/c6_link/main.c -o test/c6_link/build/c6_link_test"
    sh "test/c6_link/build/c6_link_test"
    sh "#{cc} -std=c11 -O1 -g -Wall -Wextra -Werror -I main/drivers/wifi -I test/remote_guard " \
       "main/drivers/wifi/c6_image.c main/drivers/wifi/c6_file.c main/drivers/wifi/c6_switch.c test/remote_guard/sha256.c " \
       "test/c6_link/image.c -o test/c6_link/build/c6_image_test"
    sh "test/c6_link/build/c6_image_test"
  end
end

namespace :tts do
  # The tts service's cache key, URL encoder, server-string split and HTTP
  # response reader. All of them are plain Ruby over Strings, so the shipped
  # service file runs here with a fake socket in place of the network. Run it
  # after touching flash/usr/share/services/tts.rb.
  desc "tts service tests (host Ruby, no docker, no network)"
  task :test do
    sh "ruby test/tts/run.rb"
  end
end

namespace :test do
  # Opt-in sim/integration smoke: boot the headless Linux stack through the
  # root harness and assert it reaches the boot marker and paints a frame. It
  # is deliberately NOT part of `rake test` and NOT in CI -- it needs docker,
  # a framebuffer, and BOTH repos built for Linux (rake build:linux here and in
  # fmruby-graphics-audio). Run it by hand when a change could move the boot
  # path or the first screen. Deeper scripted E2E (input injection, per-app
  # screenshots) builds on the same tools/ harness; add cases here as they land.
  # the root tools: family-mruby, or FMRB_ROOT= from a worktree
  require_relative "../tools/regress/tree"
  SIM_HARNESS = File.join(Regress::Tree::TOOLS, "dev_run_check.sh")

  desc "Headless sim boot smoke (opt-in; needs docker + both repos built for Linux)"
  task :sim do
    abort "sim harness not found at #{SIM_HARNESS}" unless File.executable?(SIM_HARNESS)
    shot = File.join(ROOT_DIR, "vendor/sim_boot_smoke.png")
    rm_f shot
    # The harness waits for "main_loop started" and downs the stack on exit;
    # a non-zero status (boot never reached) fails the task via sh.
    sh SIM_HARNESS, shot
    unless File.exist?(shot) && File.size(shot) > 1024
      abort "sim booted but produced no frame at #{shot}"
    end
    puts "sim boot smoke OK: #{shot} (#{File.size(shot)} bytes)"
  end
end
