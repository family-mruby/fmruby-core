#!/usr/bin/env ruby
# Host tests of the USB gamepad code: main/drivers/usb/hid_gamepad.c (a pad's
# layout from its report descriptor, reading reports, [[gamepad_map]]) and the
# tables hid_device_config.c reads from /etc/hid_devices.toml, built as they
# are with gcc; stub/ stands in for the RTOS, the log and the TOML wrapper.
# Pads with an entry and the built-in ones are compared with the code that read
# them before hid_gamepad.c.
#
#   ruby test/hid_gamepad/run.rb        (or: rake hid_gamepad:test)

require "tmpdir"

ROOT = File.expand_path("../..", __dir__)
USB = "#{ROOT}/main/drivers/usb"
TOMLC99 = "#{ROOT}/components/toml_parser/tomlc99"

Dir.mktmpdir("hid_gamepad") do |tmp|
  exe = File.join(tmp, "pad_test")
  toml = File.join(tmp, "toml.o")
  sanitize = ["-fsanitize=address,undefined", "-fno-sanitize-recover=all"]
  ok = system("gcc", "-std=gnu11", "-O1", "-g", "-I#{TOMLC99}", "-c", "-o", toml, "#{TOMLC99}/toml.c") &&
       system("gcc", "-std=gnu11", "-O1", "-g", "-Wall", "-Wextra", "-Werror", *sanitize,
              "-I#{__dir__}/stub", "-I#{USB}", "-I#{TOMLC99}", "-o", exe,
              "#{__dir__}/pad_test.c", "#{USB}/hid_gamepad.c", "#{USB}/hid_device_config.c",
              "#{USB}/hid_report_parser.c", toml)
  abort "hid_gamepad: build failed" unless ok
  system(exe, "#{ROOT}/flash/etc/hid_devices.toml", File.join(tmp, "hid_devices.toml")) or
    abort "hid_gamepad: FAILED"
end
