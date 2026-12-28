# Host test of the arm pilot's input (flash/app/test/arm_pilot/stick.rb): what
# is held on the keyboard and on a USB controller -> the hand's velocity. The
# shipped file is loaded with the firmware's constants; no network, no screen.
#
#   ruby doc/arm_motion/arm_pilot_test.rb
require "minitest/autorun"

# The numbers are those of lib/gems/picoruby-fmrb-const (HID usage IDs).
module FmrbConst
  KEY_F = 0x09
  KEY_R = 0x15
  KEY_RIGHT = 0x4F
  KEY_LEFT = 0x50
  KEY_DOWN = 0x51
  KEY_UP = 0x52
  GP_AXIS_LX = 0
  GP_AXIS_LY = 1
  GP_AXIS_RX = 2
  GP_AXIS_RY = 3
end

load File.expand_path("../../flash/app/test/arm_pilot/stick.rb", __dir__)

class TestArmPilotStick < Minitest::Test
  ZERO = [0.0, 0.0, 0.0].freeze
  V = ArmPilotStick::SPEEDS[1]

  def setup = @s = ArmPilotStick.new
  def key(code, on = true) = @s.take({ type: on ? :key_down : :key_up, scancode: code })
  def axis(n, v) = @s.take({ type: :gamepad_axis, gamepad_id: 0, axis: n, value: v })
  def near(want) = want.zip(@s.velocity).each { |a, b| assert_in_delta a, b, 1e-9 }

  def test_keys
    { KEY_UP: [V, 0, 0], KEY_DOWN: [-V, 0, 0], KEY_LEFT: [0, V, 0], KEY_RIGHT: [0, -V, 0],
      KEY_R: [0, 0, V], KEY_F: [0, 0, -V] }.each do |name, want|
      key(FmrbConst.const_get(name))
      near want
      key(FmrbConst.const_get(name), false)
      near ZERO
    end
  end

  def test_two_keys_are_not_faster_and_opposite_ones_cancel
    key(FmrbConst::KEY_UP)
    key(FmrbConst::KEY_LEFT)
    near [V / Math.sqrt(2), V / Math.sqrt(2), 0]
    key(FmrbConst::KEY_DOWN)
    near [0, V, 0]
  end

  def test_the_sticks_ways
    axis(FmrbConst::GP_AXIS_LY, -128) # pushed away
    near [V, 0, 0]
    axis(FmrbConst::GP_AXIS_LY, 0)
    axis(FmrbConst::GP_AXIS_LX, -128)
    near [0, V, 0]
    axis(FmrbConst::GP_AXIS_LX, 0)
    axis(FmrbConst::GP_AXIS_RY, -128)
    near [0, 0, V]
    axis(FmrbConst::GP_AXIS_RY, 127)
    near [0, 0, -V]
  end

  def test_the_middle_is_rest
    axis(FmrbConst::GP_AXIS_LX, 20)
    axis(FmrbConst::GP_AXIS_LY, -20)
    axis(FmrbConst::GP_AXIS_RY, 5)
    assert_equal ZERO, @s.velocity
    axis(FmrbConst::GP_AXIS_RX, 127) # the right stick sideways does nothing
    assert_equal ZERO, @s.velocity
  end

  def test_further_is_faster_from_nothing_to_all
    speeds = (0..127).map { |v| axis(FmrbConst::GP_AXIS_LY, -v); @s.velocity[0] }
    assert_equal speeds.sort, speeds
    assert_operator speeds[21], :<, V * 0.02
    assert_in_delta V / 2, speeds[(20 + 115) / 2], V * 0.01
    assert_in_delta V, speeds[115], 1e-9
    assert_in_delta V, speeds[127], 1e-9
  end

  # The driver sends every axis back to 0 when the controller is pulled out.
  def test_pulled_out
    axis(FmrbConst::GP_AXIS_LX, 100)
    axis(FmrbConst::GP_AXIS_RY, -90)
    refute_equal ZERO, @s.velocity
    [0, 1, 2, 3].each { |n| axis(n, 0) }
    assert_equal ZERO, @s.velocity
  end

  def test_locked_until_all_is_let_go
    key(FmrbConst::KEY_UP)
    axis(FmrbConst::GP_AXIS_LX, 100)
    @s.lock
    assert_equal ZERO, @s.velocity
    key(FmrbConst::KEY_UP, false)
    assert_equal ZERO, @s.velocity
    key(FmrbConst::KEY_LEFT) # another one meanwhile does not count either
    axis(FmrbConst::GP_AXIS_LX, 3)
    assert_equal ZERO, @s.velocity
    key(FmrbConst::KEY_LEFT, false)
    assert_equal ZERO, @s.velocity
    key(FmrbConst::KEY_UP)
    near [V, 0, 0]
  end

  # The keyboard went to another window and came back.
  def test_lost_keys_have_to_be_pressed_again
    key(FmrbConst::KEY_UP)
    @s.lose
    assert_equal ZERO, @s.velocity
    key(FmrbConst::KEY_UP)
    near [V, 0, 0]
  end

  # A stick that is still tilted then does nothing until it was at rest.
  def test_a_lost_stick_has_to_come_to_rest_once
    axis(FmrbConst::GP_AXIS_LY, -100)
    @s.lose
    [-127, -90, -30].each { |v| axis(FmrbConst::GP_AXIS_LY, v); assert_equal ZERO, @s.velocity }
    axis(FmrbConst::GP_AXIS_LY, -5)
    assert_equal ZERO, @s.velocity
    axis(FmrbConst::GP_AXIS_LY, -127)
    near [V, 0, 0]
    axis(FmrbConst::GP_AXIS_LX, -127) # each axis for itself
    near [V, 0, 0]
  end

  def test_gears
    key(FmrbConst::KEY_UP)
    [0, 1, 2].each do |n|
      @s.gear = n
      near [ArmPilotStick::SPEEDS[n], 0, 0]
    end
    @s.gear = 3
    assert_equal 2, @s.gear
  end
end
