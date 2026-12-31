#!/usr/bin/env ruby
# Host tests for the HID Inspector's mouse detection and the entry it writes
# (main/ruby/default_app/inspector/mouse_detect.rb), on reports made up in the
# formats mice use.
#
#   ruby test/hid_inspector/run.rb   (or: rake hid_inspector:test)

require_relative "../toml/host_toml"
load File.expand_path("../../main/ruby/default_app/inspector/mouse_detect.rb", __dir__)

$failed = 0
def check(what, got, want)
  return puts("  ok   #{what}") if got == want
  puts "  FAIL #{what}: got #{got.inspect}, want #{want.inspect}"
  $failed += 1
end

# A mouse: where its fields are, in bits after the Report ID.
Mouse = Struct.new(:name, :id, :bytes, :buttons, :x, :y, :size, :wheel, keyword_init: true) do
  def report(b: 0, dx: 0, dy: 0, w: 0)
    v = b << buttons
    lim = (1 << (size - 1)) - 1
    v |= (dx.clamp(-lim, lim) & ((1 << size) - 1)) << x
    v |= (dy.clamp(-lim, lim) & ((1 << size) - 1)) << y
    v |= (w & 0xFF) << wheel if wheel
    r = Array.new(bytes) { |i| (v >> (8 * i)) & 0xFF }
    id ? [id] + r : r
  end
end

MICE = [
  Mouse.new(name: "boot, 3 bytes", bytes: 3, buttons: 0, x: 8, y: 16, size: 8),
  Mouse.new(name: "8 bits with a wheel", bytes: 4, buttons: 0, x: 8, y: 16, size: 8, wheel: 24),
  Mouse.new(name: "ID, 12 bits after a reserved byte", id: 2, bytes: 7, buttons: 0, x: 16, y: 28, size: 12, wheel: 40),
  Mouse.new(name: "ID, 12 bits", id: 3, bytes: 6, buttons: 0, x: 8, y: 20, size: 12, wheel: 32),
  Mouse.new(name: "12 bits, no ID", bytes: 6, buttons: 0, x: 8, y: 20, size: 12, wheel: 32),
  Mouse.new(name: "16 bits", bytes: 8, buttons: 0, x: 16, y: 32, size: 16, wheel: 48),
  Mouse.new(name: "ID, 16 bits after one button byte", id: 1, bytes: 6, buttons: 0, x: 8, y: 24, size: 16, wheel: 40)
].freeze

# A shake: speed is its largest step, slant how much of it goes the other way.
def shake(d, m, axis, rng, speed, slant)
  80.times do |i|
    a = ((i / 6).even? ? 1 : -1) * rng.rand(1..speed)
    b = (a.abs * slant * (rng.rand - 0.5) * 2).round
    done = d.move(axis, m.report(dx: axis == 0 ? a : b, dy: axis == 0 ? b : a))
    return true if done >= 100
  end
  false
end

MICE.each do |m|
  [[4, 0.0], [15, 0.2], [60, 0.25], [120, 0.3], [600, 0.3]].each do |speed, slant|
    ok = 20.times.all? do |seed|
      rng = Random.new(seed)
      d = MouseDetect.new(m.id, m.report.length)
      shake(d, m, 0, rng, speed, slant) && (d.start_axis(1); shake(d, m, 1, rng, speed, slant)) &&
        d.move(1, m.report) && d.settle_axes &&
        (skip = m.id ? 8 : 0; d.x == [m.x + skip, m.size] && d.y == [m.y + skip, m.size])
    end
    check("#{m.name}: X and Y at up to #{speed} a report", ok, true)
  end
end

MICE.each do |m|
  rng = Random.new(1)
  d = MouseDetect.new(m.id, m.report.length)
  shake(d, m, 0, rng, 40, 0.2)
  d.move(0, m.report(b: 1, dx: 5))   # a click during the movement
  d.start_axis(1)
  shake(d, m, 1, rng, 40, 0.2)
  d.move(1, m.report)
  d.settle_axes
  got = [d.button(:left, m.report(dx: 2, dy: -1)), d.button(:left, m.report(b: 1, dx: -1)),
         d.button(:right, m.report(b: 1)), d.button(:right, m.report(b: 2, dy: 3)), d.button(:middle, m.report(b: 4, w: 1))]
  check("#{m.name}: buttons", got, [nil, :found, :known, :found, :found])
  check("#{m.name}: wheel", [d.turn(m.report(b: 4, dx: -3)), d.turn(m.report(w: -1)), d.wheel_value],
        m.wheel ? [nil, :found, -1] : [nil, nil, 0])
  check("#{m.name}: usable", d.usable?, true)
  e = FmrbToml.parse(d.entry(0x1234, 0xABCD, false))["mouse"][0]
  want = { "vid" => 0x1234, "pid" => 0xABCD, "report_len" => [m.bytes, 8].max }
  want["report_id"] = m.id if m.id
  check("#{m.name}: entry", want.keys.to_h { |k| [k, e[k]] }, want)
  check("#{m.name}: entry's places",
        [e["buttons"]["offset"], e["x"]["offset"], e["x"]["size"], e["y"]["offset"], e["wheel"] && e["wheel"]["offset"]],
        [m.buttons, m.x, m.size, m.y, m.wheel])
end

# Another report of the same device, under its own ID, says nothing here.
d = MouseDetect.new(2, 8)
check("another Report ID", [d.move(0, [3, 9, 9, 9, 9, 9, 9, 9]), d.button(:left, [3, 1])], [0, nil])

# ---- the file ----
SHIPPED = File.read(File.expand_path("../../flash/etc/hid_devices.toml", __dir__))
mice = ->(t) { FmrbToml.parse(t)["mouse"].map { |e| [e["vid"], e["pid"]] } }
lines = ->(t) { t.split("\n") }
before = mice.(SHIPPED)
one = MouseEntry.ask_native(0x1111, 0x2222)
a = MouseEntry.put(SHIPPED, 0x1111, 0x2222, one)
check("a new entry comes first", mice.(a), [[0x1111, 0x2222]] + before)
check("the shipped lines are kept", lines.(a) - lines.(one) - lines.(SHIPPED), [])
check("the gamepads are kept", FmrbToml.parse(a)["gamepad"], FmrbToml.parse(SHIPPED)["gamepad"])
b = MouseEntry.put(a, 0x1111, 0x2222, one)
check("a second save replaces it", b, a)
check("removing it gives the shipped file back", MouseEntry.remove(a, 0x1111, 0x2222), SHIPPED)
check("native format is asked for", MouseEntry.find(lines.(a), 0x1111, 0x2222)[2, 2], [true, true])
v, p = before[0]
c = MouseEntry.put(SHIPPED, v, p, MouseEntry.ask_native(v, p))
check("a shipped device: ours is taken first", mice.(c)[0, 2], [[v, p], [v, p]])
check("a shipped device: the shipped entry comes back", MouseEntry.remove(c, v, p), SHIPPED)
check("a shipped entry is not removed", MouseEntry.remove(SHIPPED, v, p), SHIPPED)
check("into an empty file", mice.(MouseEntry.put("", 1, 2, MouseEntry.ask_native(1, 2))), [[1, 2]])

puts $failed == 0 ? "hid_inspector: all passed" : "hid_inspector: #{$failed} FAILED"
exit($failed == 0 ? 0 : 1)
