# frozen_string_literal: true
#
# board_link_test.rb - how rake regress:boot and regress:checkpoint BOARD=
# pick a board (tools/regress/board_link.rb): a port of this PC first, then a
# local board on the USB host PC by VID:PID and chip. The USB host's list is
# made up; no device, no ssh:
#   ruby test/regress/board_link_test.rb   (rake regress:boot:test, part of rake test)
require "minitest/autorun"
require_relative "../../tools/regress/targets"
require_relative "../../tools/regress/board_link"

class BoardLinkTest < Minitest::Test
  BL = Regress::BoardLink

  # Stands in for tools/fmrb_remote_usb.rb.
  module FakeHost
    class Error < StandardError; end
    class << self
      attr_accessor :boards
      def host_boards = boards
    end
  end

  def setup
    @saved = %w[PORT BUSID].to_h { |k| [k, ENV.delete(k)] }
    @orig = {}
    stub(:remote_usb) { FakeHost }
    stub(:usb_host?) { true }
    stub(:ports_for) { |_| [] }
    FakeHost.boards = [
      { "busid" => "1-1.1", "vidpid" => "1a86:7523", "mode" => "local", "chip" => "esp32s3" },
      { "busid" => "1-1.2", "vidpid" => "1a86:7523", "mode" => "local", "chip" => "esp32" },
      { "busid" => "1-1.3", "vidpid" => "1a86:55d3", "mode" => "lent", "chip" => nil },
      { "busid" => "1-1.4", "vidpid" => "303a:1001", "mode" => "local", "chip" => "esp32p4" }
    ]
  end

  def teardown
    @orig.each { |name, m| BL.singleton_class.send(:define_method, name, m) }
    @saved.each { |k, v| v ? ENV[k] = v : ENV.delete(k) }
  end

  def stub(name, &blk)
    @orig[name] ||= BL.method(name)
    BL.singleton_class.send(:define_method, name, &blk)
  end

  def target(name) = Regress::TARGETS.find { |t| t.name == name }

  def test_the_chip_tells_two_ch340_boards_apart
    w = BL.locate(target("narya_v3"))
    assert w.remote?
    assert_equal "1-1.1", w.busid
  end

  def test_a_port_here_comes_first
    stub(:ports_for) { |_| ["/dev/ttyUSB0"] }
    w = BL.locate(target("narya_v3"))
    refute w.remote?
    assert_equal "/dev/ttyUSB0", w.port
  end

  def test_port_wins_over_everything
    ENV["PORT"] = "/dev/ttyACM9"
    assert_equal "/dev/ttyACM9", BL.locate(target("naryav4")).port
  end

  def test_a_lent_board_is_not_used
    assert_nil BL.locate(target("naryav4"), required: false)
    e = assert_raises(RuntimeError) { BL.locate(target("naryav4")) }
    assert_match(/rake remote:local/, e.message)
  end

  def test_busid_names_one_and_must_be_local
    ENV["BUSID"] = "1-1.4"
    assert_equal "1-1.4", BL.locate(target("tab5")).busid
    ENV["BUSID"] = "1-1.3"
    assert_raises(RuntimeError) { BL.locate(target("naryav4")) }
    ENV["BUSID"] = "1-1.2"
    e = assert_raises(RuntimeError) { BL.locate(target("narya_v3")) }
    assert_match(/esp32/, e.message)
  end

  def test_two_that_fit_ask_for_busid
    FakeHost.boards << { "busid" => "1-1.5", "vidpid" => "303a:1001", "mode" => "local", "chip" => nil }
    e = assert_raises(RuntimeError) { BL.locate(target("tab5")) }
    assert_match(/BUSID=/, e.message)
  end

  def test_without_a_usb_host_as_before
    stub(:usb_host?) { false }
    e = assert_raises(RuntimeError) { BL.locate(target("naryav4")) }
    refute_match(/USB host/, e.message)
  end
end
