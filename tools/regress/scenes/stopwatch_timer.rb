# frozen_string_literal: true
#
# The presentation timer (config/boards/stopwatch/storage/app/tool/
# stopwatch_timer.app.rb, on the StopWatch only), the
# StopWatch's startup_app: ready, running (digits and the ring drawn only
# where they change), the warning colour and buzz, zero and the time over,
# pause, the presets and a reset by holding the blue button, and the
# settings file (/home/stopwatch.toml) read, partly wrong, or broken.
# Drawn on the StopWatch only, which is what it is for. The buttons are
# GPIO stand-ins the scene presses; the I2C stand-in answers the battery
# and keeps what was written to the motor's PWM.

module StopwatchScenes
  YELLOW = 2
  BLUE = 1

  module_function

  def pressed = (@pressed ||= {})
  def writes = (@writes ||= [])

  def hardware
    @pressed = {}
    @writes = []
    Object.const_set(:FmrbHw, Module.new) unless Object.const_defined?(:FmrbHw)
    FmrbHw.const_set(:PIN_I2C1_SDA, 47) unless FmrbHw.const_defined?(:PIN_I2C1_SDA)
    FmrbHw.const_set(:PIN_I2C1_SCL, 48) unless FmrbHw.const_defined?(:PIN_I2C1_SCL)
    gpio = Class.new do
      def initialize(pin, *)
        @pin = pin
      end

      def read = StopwatchScenes.pressed[@pin] ? 0 : 1
    end
    gpio.const_set(:IN, 1)
    Object.const_set(:GPIO, gpio)
    i2c = Class.new do
      def initialize(**) = nil
      def close = nil

      def write(addr, *data)
        StopwatchScenes.writes << [addr, data.flatten]
        data.flatten.length
      end

      # The M5PM1: 3,900 mV on the battery, no USB.
      def read(_addr, _len, reg)
        reg == 0x22 ? [3900 & 0xFF, 3900 >> 8].pack("C*") : [0, 0].pack("C*")
      end
    end
    Object.const_set(:I2C, i2c)
  end

  # The motor's last PWM write: "on" or "off".
  def motor_mark(s)
    w = writes.reverse.find { |a, d| a == 0x4F && d[0] == 0x1B }
    s.mark("motor #{w && (w[1][2] & 0x80) != 0 ? 'on' : 'off'} (#{writes.length} writes)")
  end

  def press(s, pin, ms)
    pressed[pin] = true
    s.run(ms, max_ms: 20)
    pressed[pin] = false
    s.run(60, max_ms: 20)
  end
end

Regress.app "stopwatch_timer", "config/boards/stopwatch/storage/app/tool/stopwatch_timer.app.rb" do
  on { |t| t.name == "stopwatch" }
  prelude { |_s| StopwatchScenes.hardware }

  scene "ready" do |s|
    s.start
    s.run(100, max_ms: 20)
  end

  # Start the first preset (5 min), run 3 s: the ring and the seconds move.
  scene "running" do |s|
    s.start
    StopwatchScenes.press(s, StopwatchScenes::YELLOW, 60)
    s.run(3000, max_ms: 20)
    StopwatchScenes.motor_mark(s)
  end

  # 2 min left: orange and a buzz; then zero: red, a long buzz, time over.
  scene "warn_and_over" do |s|
    s.start
    StopwatchScenes.press(s, StopwatchScenes::YELLOW, 60)
    s.wait(180_500)
    s.run(200, max_ms: 20)
    StopwatchScenes.motor_mark(s)
    s.run(600, max_ms: 20)
    StopwatchScenes.motor_mark(s)
    s.wait(120_000)
    s.run(200, max_ms: 20)
    StopwatchScenes.motor_mark(s)
    s.wait(65_000)
    s.run(1200, max_ms: 20)
    StopwatchScenes.motor_mark(s)
  end

  # Pause and resume with yellow; the count stops while paused.
  scene "pause" do |s|
    s.start
    StopwatchScenes.press(s, StopwatchScenes::YELLOW, 60)
    s.run(2000, max_ms: 20)
    StopwatchScenes.press(s, StopwatchScenes::YELLOW, 60)
    s.wait(10_000)
    s.run(100, max_ms: 20)
    StopwatchScenes.press(s, StopwatchScenes::YELLOW, 60)
    s.run(1000, max_ms: 20)
  end

  # Blue steps through the presets; held, it resets a running timer.
  scene "presets_and_reset" do |s|
    s.start
    StopwatchScenes.press(s, StopwatchScenes::BLUE, 60)
    StopwatchScenes.press(s, StopwatchScenes::BLUE, 60)
    StopwatchScenes.press(s, StopwatchScenes::YELLOW, 60)
    s.run(2000, max_ms: 20)
    StopwatchScenes.press(s, StopwatchScenes::BLUE, 1000)
    s.run(100, max_ms: 20)
  end

  # Keys stand in for the buttons on the simulator.
  scene "keys" do |s|
    s.start
    s.key("n")
    s.key(:enter)
    s.run(1500, max_ms: 20)
    s.key("r")
    s.run(100, max_ms: 20)
  end

  # Dims after 30 s without a press while stopped; a press only wakes it.
  scene "dim" do |s|
    s.start
    s.wait(31_000)
    s.run(100, max_ms: 20)
    StopwatchScenes.press(s, StopwatchScenes::BLUE, 60)
    StopwatchScenes.press(s, StopwatchScenes::BLUE, 60)
  end

  # No settings file: the app writes one with every key and its comment.
  scene "first_boot_writes_settings" do |s|
    s.start
    s.run(100, max_ms: 20)
    text = File.exist?("/home/stopwatch.toml") ? File.read("/home/stopwatch.toml") : ""
    keys = text.lines.grep(/\A[a-z_]+ =/).map { |l| l.split(" ")[0] }
    s.mark("written #{text.lines.length} lines; keys #{keys.join(' ')}")
    s.mark("comments #{text.lines.count { |l| l.start_with?('#') }}")
  end

  # The new keys: two warnings with their own colours and buzzes, the preset
  # chosen at boot, sound on, colours, and no counting past zero.
  scene "settings_warn_list" do |s|
    s.seed("/home/stopwatch.toml", <<~TOML)
      presets_min = [3, 10]
      start_min = 3
      warn = [{min = 1, color = "#FF00FF", vibrate_count = 3, vibrate_ms = 100}, {min = 2, color = "yellow", vibrate_count = 1, vibrate_ms = 300}]
      zero_vibrate_count = 2
      zero_vibrate_ms = 500
      count_over = false
      color_run = "cyan"
      sound = true
      sound_volume = 9
    TOML
    s.start
    StopwatchScenes.press(s, StopwatchScenes::YELLOW, 60)
    s.wait(60_500)
    s.run(200, max_ms: 20)
    StopwatchScenes.motor_mark(s)
    s.wait(60_000)
    s.run(200, max_ms: 20)
    StopwatchScenes.motor_mark(s)
    s.wait(65_000)
    s.run(1500, max_ms: 20)
    StopwatchScenes.motor_mark(s)
  end

  scene "settings" do |s|
    s.seed("/home/stopwatch.toml", <<~TOML)
      presets_min = [3, 45]
      warn_min = 1
      vibrate = false
      brightness = 200
      dim_after_sec = 0
    TOML
    s.start
    StopwatchScenes.press(s, StopwatchScenes::YELLOW, 60)
    s.wait(120_500)
    s.run(200, max_ms: 20)
    StopwatchScenes.motor_mark(s)
  end

  # Values out of range fall back one by one; a broken file gives the defaults.
  scene "settings_wrong" do |s|
    s.seed("/home/stopwatch.toml", <<~TOML)
      presets_min = [0, 200, "x"]
      warn_min = -1
      vibrate_strength = 999
    TOML
    s.start
    s.run(100, max_ms: 20)
  end

  scene "settings_broken" do |s|
    s.seed("/home/stopwatch.toml", "presets_min = [5, \n")
    s.start
    s.run(100, max_ms: 20)
  end
end
