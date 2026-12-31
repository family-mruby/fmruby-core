# frozen_string_literal: true
#
# The HID Inspector (main/ruby/default_app/inspector.app.rb) with a mouse of
# the scene's own: its raw reports and the system's events, step by step.

module HidInspectorScene
  TOML = "/etc/hid_devices.toml"
  MOUSE = { type: "MOUSE", vid: 0x1234, pid: 0x5678, slot: 1, report_len: 3 }.freeze
  PAD = { type: "GAMEPAD", vid: 0x056E, pid: 0x2026, slot: 0, report_len: 8 }.freeze

  module_function

  # ID 2, buttons, X and Y of 12 bits, wheel
  def twelve(b: 0, dx: 0, dy: 0, w: 0)
    x = dx & 0xFFF
    y = dy & 0xFFF
    [2, b, x & 0xFF, (x >> 8) | ((y & 15) << 4), y >> 4, w & 0xFF]
  end

  def boot(b: 0, dx: 0, dy: 0, w: 0) = [b, dx & 0xFF, dy & 0xFF]

  def raw(s, r)
    s.wait(70)
    s.app.send(:on_control, { "cmd" => "hid_raw", "slot" => MOUSE[:slot], "data" => r })
  end

  # Back and forth; os: the cursor goes along.
  def shake(s, form, axis, os: true)
    40.times do |i|
      v = (i / 5).even? ? 20 + i % 5 : -20 - i % 5
      side = i % 3 - 1
      raw(s, send(form, dx: axis == :h ? v : side, dy: axis == :h ? side : v))
      s.event({ type: :mouse_move, x: 200 + (axis == :h ? v : 0), y: 100 + (axis == :h ? 0 : v) }) if os
    end
    raw(s, send(form))
  end

  def press(s, form, bit, os)
    raw(s, send(form, b: bit))
    s.event({ type: :mouse_down, button: os, x: 200, y: 100 }) if os
    s.update
    raw(s, send(form))
    s.event({ type: :mouse_up, button: os, x: 200, y: 100 }) if os
    s.update
  end

  def moves(s, form, os: true)
    s.start
    s.update
    shake(s, form, :h, os: os)
    s.update
    # The first shake finds the mouse; the next ones count once it stood still.
    s.run(600)
    shake(s, form, :h, os: os)
    s.update
    s.run(600)
    shake(s, form, :v, os: os)
    s.run(600)
  end
end

Regress.app "hid_inspector", "main/ruby/default_app/inspector.app.rb" do
  on { |t| t.family != "mini" }
  window fullscreen: true, any_size: true, name: "HID Inspector"
  klass "InspectorApp"
  hi = HidInspectorScene

  scene "nothing", lang: "ja" do |s|
    s.start
    s.key :space
    s.update
  end

  # Its wheel is not in the file: the only thing that does not arrive.
  %w[en ja].each do |lang|
    scene "wheel_#{lang}", lang: lang do |s|
      s.env.extra[:usb] = [hi::PAD, hi::MOUSE]
      s.seed(hi::TOML, "# HID Device Configuration\n")
      hi.moves(s, :twelve)
      hi.press(s, :twelve, 1, 1)
      hi.press(s, :twelve, 1, 1)
      hi.press(s, :twelve, 2, 3)
      s.key :backspace
      s.update
      hi.press(s, :twelve, 2, 3)
      hi.press(s, :twelve, 4, 2)
      hi.raw(s, hi.twelve(w: 1))
      s.update
      hi.raw(s, hi.twelve(b: 1, dx: 30, dy: -20))
      s.update
      s.key "s"
      s.update
      s.mark(File.read(hi::TOML))
    end
  end

  # Boot format, read correctly, with no wheel in it.
  scene "boot", lang: "ja" do |s|
    s.env.extra[:usb] = [hi::MOUSE]
    s.seed(hi::TOML, "")
    hi.moves(s, :boot)
    hi.press(s, :boot, 1, 1)
    hi.press(s, :boot, 2, 3)
    hi.press(s, :boot, 4, 2)
    s.key :space
    s.update
    s.key "w"
    s.update
    s.key :esc
    s.key "w"
    s.key :enter
    s.update
    s.mark(File.read(hi::TOML))
  end

  # Nothing of it reaches the system.
  scene "dead" do |s|
    s.env.extra[:usb] = [hi::MOUSE]
    hi.moves(s, :twelve, os: false)
    hi.press(s, :twelve, 1, nil)
    s.key :space
    s.key :space
    s.key :space
    s.update
    s.key :enter
    s.update
  end
end
