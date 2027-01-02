# frozen_string_literal: false
#
# Host test of the kernel's mouse routing for the maximize button and a
# double-click on a title (doc/window_maximize): the real input_router.rb and
# window_manager.rb over stand-ins for the kernel's C functions. Run by
# test/window/run.rb.

ROOT = File.expand_path("../..", __dir__)

module FmrbConst
  MSG_TYPE_APP_CONTROL = 0
  MSG_TYPE_HID_EVENT = 3
end

module Machine
  class << self
    attr_accessor :board_millis
  end
  self.board_millis = 1000
end

module Log
  @errors = []
  class << self
    attr_reader :errors
    def info(_m) = nil
    def warn(_m) = nil
    def debug(_m) = nil
    def error(m) = @errors << m
  end
end

module MessagePack
  def self.pack(h) = h
end

require "#{ROOT}/main/ruby/kernel/fmrb_kernel/window_manager.rb"
require "#{ROOT}/main/ruby/kernel/fmrb_kernel/input_router.rb"

class RouterKernel
  include WindowManagerMixin
  include InputRouterMixin

  attr_reader :calls, :wins, :capture_mode
  attr_accessor :fullscreen_pid

  def initialize
    # The ivars fmrb_kernel.rb gives the mixins.
    @window_list = []
    @window_list_dirty = true
    @window_list_gen = -1
    @desktop_pid = 2
    @hid_target_pid = nil
    @desktop_overlay_active = false
    @desktop_overlay_rect = { x: 0, y: 0, w: 0, h: 0 }
    @drag_offset_x = @drag_offset_y = @drag_min_y = 0
    @drag_moved = false
    @press_x = @press_y = @press_ms = 0
    @press_data = ""
    @title_pid = -1
    @title_ms = @title_x = @title_y = @title_win_x = @title_win_y = 0
    @hid_lat_n = @hid_lat_sum = @hid_lat_max = 0
    @hid_lat_ge1 = @hid_lat_ge5 = @hid_lat_ge10 = @hid_lat_gt25 = 0
    @calls = []
    @wins = {
      2 => win(2, "system_desktop", 0, 0, 426, 240, 0, resizable: false, vm_type: :native),
      3 => win(3, "editor", 20, 20, 200, 150, 5),
      4 => win(4, "counter", 240, 30, 120, 90, 4, resizable: false),
      5 => win(5, "lua_app", 240, 130, 120, 90, 3, vm_type: :lua),
      6 => win(6, "bare", 20, 180, 100, 50, 2, frameless: true, drag: 1)
    }
  end

  def win(pid, name, x, y, w, h, z, **o)
    { pid: pid, app_name: name, x: x, y: y, width: w, height: h, z_order: z, resizable: true,
      min_width: 0, min_height: 0, vm_type: :mruby, drag: 0, frameless: false }.merge(o)
  end

  def _get_window_list = @wins.values.map(&:dup)
  def _window_list_gen = 0
  def _window_hit?(_p, _x, _y) = true
  def _set_hid_target(_p) = true
  def _bring_to_front(_p) = true
  def _get_app_info(pid) = @wins[pid] && { vm_type: @wins[pid][:vm_type] }
  def app_suspended?(_p) = false
  def focusable?(_p) = true

  def _send_raw_message(pid, type, data)
    @calls << if type == FmrbConst::MSG_TYPE_HID_EVENT
                [%i[x x x move down up][data.getbyte(0)], pid]
              else
                [data["cmd"].to_sym, pid]
              end
    true
  end
  alias _try_send_raw_message _send_raw_message

  def _update_window_position(pid, x, y)
    @wins[pid][:x] = x
    @wins[pid][:y] = y
    @calls << [:place, pid, x, y]
    true
  end

  def _update_window_size(pid, w, h)
    @wins[pid][:width] = w
    @wins[pid][:height] = h
    @calls << [:size, pid, w, h]
    true
  end

  def _toggle_window_max(pid)
    @calls << [:toggle, pid]
    true
  end

  def ev(sub, x, y, button = 1)
    handle_hid_event(data: [sub, button, x, y].pack("CCvv"), src_pid: 1)
  end
  def down(x, y, b = 1) = ev(4, x, y, b)
  def up(x, y, b = 1) = ev(5, x, y, b)
  def move(x, y) = ev(3, x, y, 0)

  # What was called since the last look.
  def took
    c = @calls
    @calls = []
    c
  end
end

$count = 0
$fail = 0
def check(what, got, want)
  $count += 1
  return if got == want
  $fail += 1
  puts "router: #{what}: got #{got.inspect}, want #{want.inspect}"
end

def wait(ms) = Machine.board_millis += ms

# The editor is 200 wide at (20, 20): the button's middle is at (203, 25).
BTN = [20 + 200 - 17, 20 + 5].freeze

k = RouterKernel.new

# Press and release on the button: the app has both, then the toggle.
k.down(*BTN)
check("the button's press", [k.took, k.capture_mode], [[[:down, 3]], :max])
k.up(*BTN)
check("its release", [k.took, k.capture_mode], [[[:up, 3], [:toggle, 3]], nil])

# Its edges: 5 px around the middle, and the close button's side.
[[-5, -5, true], [5, 5, true], [-6, 0, false], [6, 0, false]].each do |dx, dy, on|
  wait 1000
  k.down(BTN[0] + dx, BTN[1] + dy)
  k.up(BTN[0] + dx, BTN[1] + dy)
  check("#{dx},#{dy} from the middle", k.took.include?([:toggle, 3]), on)
end

# Let go off it: nothing. No drag meanwhile.
wait 1000
k.down(*BTN)
k.move(100, 100)
k.up(100, 100)
check("let go off the button", k.took, [[:down, 3], [:move, 3], [:up, 3]])

# The right button does nothing, nor does it end the left one's press.
k.down(BTN[0], BTN[1], 3)
k.up(BTN[0], BTN[1], 3)
check("the right button", k.took, [[:down, 3], [:up, 3]])
k.down(*BTN)
k.up(BTN[0], BTN[1], 3)
k.up(*BTN)
check("another button let go meanwhile", k.took, [[:down, 3], [:up, 3], [:up, 3], [:toggle, 3]])

# A window that cannot be resized: the same place drags it, as before.
wait 1000
k.down(240 + 120 - 17, 35)
check("no button on a window that cannot be resized", k.capture_mode, :drag)
k.up(240 + 120 - 17, 35)
k.took
k.down(240 + 120 - 11, 35)
check("and the drag reaches up to the close button", k.capture_mode, :drag)
k.up(240 + 120 - 11, 35)
k.took
2.times { k.down(300, 35); k.up(300, 35); wait 100 }
check("nor a double-click", k.took.map(&:first), %i[down up down up])

# A title's double-click: the second press and its release are not passed on.
wait 1000
k.down(100, 25)
k.up(100, 25)
wait 200
check("the first click", k.took, [[:down, 3], [:up, 3]])
k.down(102, 27)
check("the second press", [k.took, k.capture_mode], [[[:toggle, 3]], :taken])
k.move(140, 60)
k.up(140, 60)
check("its move and release", [k.took, k.capture_mode], [[], nil])
k.down(100, 25)
k.up(100, 25)
check("a third one is a first again", k.took, [[:down, 3], [:up, 3]])

# Too late, too far, and on the menu button or the maximize button.
def clicks(k, a, b, ms)
  wait 1000
  k.down(*a)
  k.up(*a)
  wait ms
  k.down(*b)
  k.up(*b)
  k.took.include?([:toggle, 3])
end
check("400 ms", clicks(k, [100, 25], [100, 25], 400), true)
check("401 ms", clicks(k, [100, 25], [100, 25], 401), false)
check("4 px", clicks(k, [100, 24], [104, 28], 100), true)
check("5 px", clicks(k, [100, 25], [105, 25], 100), false)
check("on the menu button", clicks(k, [25, 25], [25, 25], 100), false)
check("the title's left end", clicks(k, [34, 25], [34, 25], 100), true)
check("the title's right end", clicks(k, [197, 25], [197, 25], 100), true)
check("under the title", clicks(k, [100, 31], [100, 31], 100), false)
check("one window, then another",
      begin
        wait 1000
        k.down(100, 25); k.up(100, 25); k.down(300, 135); k.up(300, 135)
        k.took.any? { |c| c[0] == :toggle }
      end, false)

# The first click's hand shook: the window is put back before the toggle.
wait 1000
k.took
k.down(100, 25)
k.move(102, 26)
k.up(102, 26)
k.took
wait 100
k.down(101, 26)
check("a shaken first click", k.took, [[:place, 3, 20, 20], [:toggle, 3]])
k.up(101, 26)
# Dragged away and pressed again at once: a drag, not a click.
wait 1000
k.down(100, 25)
k.move(103, 29)
k.move(110, 40)
k.up(110, 40)
wait 50
k.took
k.down(110, 40)
check("a press after a drag", [k.took, k.capture_mode], [[[:down, 3]], :drag])
k.up(110, 40)
k.wins[3][:x] = 20
k.wins[3][:y] = 20

# Not for a frameless window, nor a fullscreen one.
wait 1000
k.took
2.times { k.down(70, 185); k.up(70, 185); wait 100 }
k.down(20 + 100 - 17, 185)
k.up(20 + 100 - 17, 185)
check("a frameless window", k.took.any? { |c| c[0] == :toggle }, false)
k.fullscreen_pid = 3
2.times { k.down(100, 25); k.up(100, 25); wait 100 }
k.down(*BTN)
k.up(*BTN)
check("a fullscreen window", k.took.any? { |c| c[0] == :toggle }, false)
k.fullscreen_pid = nil

# The end of a drag is told to every app whose frame has the button.
wait 1000
k.down(300, 135)
k.move(310, 140)
k.up(310, 140)
check("a Lua app is told it was moved", k.took.last, [:moved, 5])

check("errors", Log.errors, [])
if $fail > 0
  puts "window router: #{$fail} of #{$count} checks failed"
  exit 1
end
puts "window router: #{$count} checks passed (the button, a title's double-click, drags)"
