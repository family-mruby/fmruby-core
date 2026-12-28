# frozen_string_literal: true
#
# targets.rb - the boards every regression check walks (doc/regression/
# usage.md). One line per board. Adding a board is adding a line here: its
# screen joins every scene that applies to it (rake regress, records under
# test/regress/baseline/), and a board with firmware joins the size table
# (rake regress:size, test/regress/size_baseline.json).
#
#   name    the board (FMRB_HW_TARGET's spelling, lower case)
#   family  FmrbConst::HW_FAMILY: "modern", "retro" or "mini"
#   screen  [w, h] the display (system_conf display_width/height)
#   hires   [w, h] the high-resolution fullscreen screen (fullscreen_hires
#           apps start at this size), or nil where there is none
#   plain   [w, h] the screen a plain fullscreen app (one that declares
#           neither fullscreen_hires nor fullscreen_any_size) is switched to,
#           or nil where it gets the screen: Modern's 640x360 screen shows
#           such an app at 426x240 (doc/modern_resolution R1b)
#   margin  [x, y] system_conf display_margin_x/y: a fullscreen app gets the
#           screen minus this
#   app     [w, h] system_conf default_user_app_width/height (the window of
#           an .app.toml without a size)
#   font_ja false for a build without the efontJA fonts (FMRB_FONT_JA=0:
#           misaki 8 only)
#   conf    config/<conf>: copied to /etc/system_conf.toml for the scene
#           (theme, language), with the screen lines checked against `screen`
#   exclude config/<exclude>: the board's storage_exclude list (nil: none).
#           An app whose file the board leaves out is not drawn for it, so a
#           new board's list says by itself which apps it runs. The lists
#           only the board's image reads (config/image_exclude_common.txt,
#           boards/<board>/image_exclude.txt) are not part of that: the sim has
#           those apps. image_carries? reads them, for a flashed board.
#   include config/<include>: the board's allowlist (nil: none), with
#           config/storage_include_common.txt beside it: a board that has one
#           (the Mini boards) carries only the paths listed there, and the
#           files every image leaves out to be sent over WiFi when wanted
#           (config/storage_exclude_common.txt: the test apps), which the
#           scenes still draw for it. A file under config/boards/<board>/
#           storage/ (the files only that board's image carries) is carried
#           by that board alone.
#   firmware FMRB_HW_TARGET of its ESP32 firmware (nil: no firmware, the
#           browser build). rake regress:size builds every board that has one
#   build   build options of that firmware beyond FIRMWARE_ENV (a board's
#           Rakefile BOARD_BUILD_DEFAULTS; rake regress:size checks the two
#           agree)
#   size_default  built by a plain rake regress:size: one board per chip
#           (S3, P4). App and gem changes move every board alike, so these
#           two are enough; ALL=1 builds every board with firmware (for a
#           change to drivers, sdkconfig, partitions, storage excludes, or
#           a new board)
#   serial  how rake regress:boot (tools/regress/boot.rb) reaches the board:
#           usb   "vid:pid" of its serial port (the port is looked up by it;
#                 PORT= when two boards share one, the Espressif native USB
#                 303a:1001 on the Tab5, StickS3 and AtomS3R)
#           chip  esptool's name of the chip: tells a board kept on the USB
#                 host PC (tools/remote_usb/README.md, local mode) from
#                 another with the same VID:PID (the NARYA v3's S3 and the
#                 WROVER, both CH340; the Tab5 and the AtomS3R)
#           reset "rts": an external USB-UART bridge, RTS pulses EN (the
#                 esptool circuit) and opening without it does not reset;
#                 "open": the chip's own USB-Serial-JTAG, opening the port
#                 reboots it by itself (no pulse is sent)
#           baud  the console's baud rate; flash_baud the app-only flash
#                 (115200 when 460800 is unreliable under WSL2)
#           Only the P4-Nano (NARYAv4) values were checked by regress:boot
#           itself (doc/regression/report/rg4.md); the others come from the
#           earlier device reports.
#
# Boards with the same screen (everything above but name and conf) draw the
# same picture, so they share one set of records: the profile. Tab5 and the
# browser build are one profile, NARYAv4 (640x360) another; a new board with
# a new screen size is a new profile.
module Regress
  # The build options every firmware in the size table is built with, so the
  # table does not move with a developer's .env (the standard configuration:
  # Spinel kernel and editor, mruby desktop; the boards with a desktop (the
  # NARYAv3 and the Modern ones) make it the Spinel one in their `build`, as
  # their board defaults do). Empty means "off" (the Rakefile
  # passes these three through as they are). A board's `build` overrides.
  FIRMWARE_ENV = {
    "FMRB_KERNEL_ENGINE" => "spinel",
    "FMRB_APP_ENGINE_DESKTOP" => "mruby",
    "FMRB_APP_ENGINE_EDITOR" => "spinel",
    "FMRB_FFT_SPINEL" => "1",
    "FMRB_FONT_JA" => "1",
    "FMRB_ASTERISM" => "0",
    "FMRB_IMU" => "0",
    "FMRB_EDITOR" => "1",
    "FMRB_OTHER_LANGS" => "1",
    "FMRB_DESKTOP" => "1",
    "FMRB_APPSTORE" => "1",
    "FMRB_GC_PROFILE" => "",
    "FMRB_TASK_SELF_TICK" => "",
    "FMRB_DISPLAY_BACKEND" => "",
    "FMRB_PICO_AOT" => "0"
  }.freeze

  # The Modern boards (Rakefile MODERN_BUILD_DEFAULTS).
  MODERN_BUILD = { "FMRB_APP_ENGINE_DESKTOP" => "spinel", "FMRB_PICO_AOT" => "1" }.freeze

  # The AtomS3R, StickS3, StopWatch and StackChan (Rakefile MINI_BUILD_DEFAULTS).
  MINI_BUILD = {
    "FMRB_APP_ENGINE_EDITOR" => "mruby",
    "FMRB_FFT_SPINEL" => "0",
    "FMRB_FONT_JA" => "0",
    "FMRB_ASTERISM" => "1",
    "FMRB_EDITOR" => "0",
    "FMRB_OTHER_LANGS" => "0",
    "FMRB_DESKTOP" => "0",
    "FMRB_APPSTORE" => "0"
  }.freeze

  Target = Struct.new(:name, :family, :screen, :hires, :plain, :margin, :app, :font_ja, :conf, :exclude, :include, :firmware,
                      :build, :size_default, :serial, keyword_init: true) do
    # The environment its firmware is built with (FMRB_HW_TARGET included).
    def firmware_env
      FIRMWARE_ENV.merge(build || {}).merge("FMRB_HW_TARGET" => firmware)
    end

    # What decides the picture. Two targets with the same key draw the same.
    def profile_key
      [family, screen, hires, plain, margin, app, font_ja]
    end

    # The fullscreen size an app gets, as the kernel's
    # fmrb_app_fullscreen_size_for decides it: hires for a fullscreen_hires
    # app, plain for an app that declares neither, else the screen.
    def fullscreen_size(hires_app, any_size_app = false)
      return hires if hires_app && hires
      return plain if plain && !hires_app && !any_size_app
      [screen[0] - margin[0], screen[1] - margin[1]]
    end

    # Whether the board's storage carries the file ("flash/app/demo/x.app.rb").
    def carries?(file, core)
      if (m = file.match(%r{\Aconfig/boards/([^/]+)/storage/}))
        return !firmware.nil? && m[1] == firmware.downcase
      end
      return true unless file.start_with?("flash/")
      rel = file.sub(%r{\Aflash/}, "")
      if include
        @included ||= path_list(core, "storage_include_common.txt") + path_list(core, include)
        @sent_later ||= path_list(core, "storage_exclude_common.txt")
        return under?(rel, @included) || under?(rel, @sent_later)
      end
      return true if exclude.nil?
      @excluded ||= path_list(core, exclude)
      !under?(rel, @excluded)
    end

    # The paths of a list under config/ (one per line, # starts a comment).
    def path_list(core, name)
      File.readlines(File.join(core, "config", name)).map { |l| l.sub(/#.*/, "").strip }.reject(&:empty?)
    end

    # Whether rel is one of the paths or lies under one.
    def under?(rel, paths)
      paths.any? { |e| rel == e.chomp("/") || rel.start_with?(e.chomp("/") + "/") }
    end

    # Whether the board's own storage image carries the file: carries? and
    # the lists only the image reads (config/image_exclude_common.txt and
    # boards/<board>/image_exclude.txt, doc/archive/launcher_curation: apps from the App
    # Store, development tools sent over WiFi). For a tool that drives a
    # flashed board; the sim and the scenes keep using carries?, since the
    # simulator has those files. A target without firmware is carries?.
    def image_carries?(file, core)
      return false unless carries?(file, core)
      return true if firmware.nil? || !file.start_with?("flash/")
      @image_excluded ||= image_exclude_files(core).flat_map do |f|
        File.readlines(f).map { |l| l.sub(/#.*/, "").strip }.reject(&:empty?)
      end
      !under?(file.sub(%r{\Aflash/}, ""), @image_excluded)
    end

    # config/image_exclude_common.txt and this board's, those that exist (the
    # board's sits beside its storage_exclude or storage_include list).
    def image_exclude_files(core)
      names = ["image_exclude_common.txt"]
      list = exclude || include
      names << File.join(File.dirname(list), "image_exclude.txt") if list
      names.map { |n| File.join(core, "config", n) }.select { |f| File.file?(f) }
    end
  end

  TARGETS = [
    Target.new(name: "narya_v3", family: "retro", screen: [320, 240], hires: nil, margin: [2, 16], app: [280, 180],
               font_ja: true, conf: "boards/naryav3/system_conf.toml", exclude: "boards/naryav3/storage_exclude.txt",
               firmware: "NARYAv3", build: { "FMRB_ASTERISM" => "1", "FMRB_APP_ENGINE_DESKTOP" => "spinel" }, size_default: true,
               serial: { usb: "1a86:7523", chip: "esp32s3", reset: "rts", baud: 115_200, flash_baud: 115_200 }),
    Target.new(name: "tab5", family: "modern", screen: [426, 240], hires: [640, 360], margin: [0, 0], app: [386, 180],
               font_ja: true, conf: "boards/tab5/system_conf.toml", exclude: "boards/tab5/storage_exclude.txt",
               firmware: "TAB5", build: MODERN_BUILD, size_default: true,
               serial: { usb: "303a:1001", chip: "esp32p4", reset: "open", baud: 115_200, flash_baud: 115_200 }),
    # The P4-Nano's default is 640x360 (doc/modern_resolution R2); the Tab5,
    # the browser build and the Modern sim keep 426x240.
    Target.new(name: "naryav4", family: "modern", screen: [640, 360], hires: nil, plain: [426, 240], margin: [0, 0],
               app: [386, 180],
               font_ja: true, conf: "boards/naryav4/system_conf.toml", exclude: "boards/naryav4/storage_exclude.txt",
               firmware: "NARYAv4", build: MODERN_BUILD,
               serial: { usb: "1a86:55d3", chip: "esp32p4", reset: "rts", baud: 115_200, flash_baud: 460_800 }),
    # The CoreP4X's square 480x480 LCD, used at 1x (doc/corep4x). No
    # high-resolution switch: every fullscreen app gets 480x480. Its serial
    # is the P4's own USB-Serial-JTAG (USB-C, GPIO26/27) like the Tab5's;
    # the values are not yet checked by regress:boot on the board.
    Target.new(name: "corep4x", family: "modern", screen: [480, 480], hires: nil, margin: [0, 0], app: [386, 180],
               font_ja: true, conf: "boards/corep4x/system_conf.toml", exclude: "boards/corep4x/storage_exclude.txt",
               firmware: "COREP4X", build: MODERN_BUILD,
               serial: { usb: "303a:1001", chip: "esp32p4", reset: "open", baud: 115_200, flash_baud: 115_200 }),
    Target.new(name: "wasm", family: "modern", screen: [426, 240], hires: [640, 360], margin: [0, 0], app: [386, 180],
               font_ja: true, conf: "boards/wasm/system_conf.toml"),
    Target.new(name: "sticks3", family: "mini", screen: [240, 135], hires: nil, margin: [0, 0], app: [240, 135],
               font_ja: false, conf: "boards/sticks3/system_conf.toml", include: "boards/sticks3/storage_include.txt",
               firmware: "STICKS3", build: MINI_BUILD.merge("FMRB_IMU" => "1"),
               serial: { usb: "303a:1001", chip: "esp32s3", reset: "open", baud: 115_200, flash_baud: 460_800 }),
    Target.new(name: "atoms3r", family: "mini", screen: [128, 128], hires: nil, margin: [0, 0], app: [128, 128],
               font_ja: false, conf: "boards/atoms3r/system_conf.toml", include: "boards/atoms3r/storage_include.txt",
               firmware: "ATOMS3R", build: MINI_BUILD,
               serial: { usb: "303a:1001", chip: "esp32s3", reset: "open", baud: 115_200, flash_baud: 115_200 }),
    # M5Stack StopWatch: a round 466x466 AMOLED (doc/stopwatch_timer/).
    Target.new(name: "stopwatch", family: "mini", screen: [466, 466], hires: nil, margin: [0, 0], app: [466, 466],
               font_ja: false, conf: "boards/stopwatch/system_conf.toml", include: "boards/stopwatch/storage_include.txt",
               firmware: "STOPWATCH", build: MINI_BUILD.merge("FMRB_IMU" => "1"),
               serial: { usb: "303a:1001", chip: "esp32s3", reset: "open", baud: 115_200, flash_baud: 460_800 }),
    # M5Stack StackChan (K151): a CoreS3's 320x240 LCD (doc/stackchan/). The
    # one Mini board with the Japanese fonts.
    Target.new(name: "stackchan", family: "mini", screen: [320, 240], hires: nil, margin: [0, 0], app: [320, 240],
               font_ja: true, conf: "boards/stackchan/system_conf.toml", include: "boards/stackchan/storage_include.txt",
               firmware: "STACKCHAN", build: MINI_BUILD.merge("FMRB_FONT_JA" => "1"),
               serial: { usb: "303a:1001", chip: "esp32s3", reset: "open", baud: 115_200, flash_baud: 460_800 })
  ].freeze
end
