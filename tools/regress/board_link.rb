# frozen_string_literal: true
#
# board_link.rb - where a connected board's serial line is, for the board
# tools (rake regress:boot: boot.rb, doc/regression/usage.md chapter 8; rake
# regress:checkpoint BOARD=: checkpoint_board.rb, chapter 12).
#
# A board is either
#   - a port of this PC: plugged in here, or lent by the USB host PC over
#     usbip (rake attach). Found by its VID:PID (targets.rb serial[:usb]);
#     PORT= names one. This is how it always was
#   - a board kept on the USB host PC in local mode (USB_HOST in .env,
#     ../fmrb_remote_usb.rb, tools/remote_usb/README.md): flashing and the
#     serial line run on that PC. Found when no port here has the VID:PID,
#     by VID:PID and chip (serial[:chip]) among the host's local boards;
#     BUSID= names one. The line is read over ssh: a capture of its own from
#     a reset (Stream, regress:boot), or the standing capture's log as it
#     grows (Follow, regress:checkpoint)
require "fileutils"
require_relative "../build_env"

module Regress
  module BoardLink
    CORE = File.expand_path("../..", __dir__)

    Where = Struct.new(:port, :busid) do
      def remote? = !busid.nil?
      def to_s = remote? ? "#{busid} on the USB host PC" : port
    end

    module_function

    # Serial ports of this PC whose USB device has this VID:PID.
    def ports_for(vidpid)
      vid, pid = vidpid.downcase.split(":")
      Dir["/sys/class/tty/{ttyACM,ttyUSB}*"].sort.filter_map do |tty|
        dir = File.realpath(File.join(tty, "device")) rescue next
        dir = File.dirname(dir) until dir == "/" || File.exist?(File.join(dir, "idVendor"))
        next if dir == "/"
        v = File.read(File.join(dir, "idVendor")).strip
        p = File.read(File.join(dir, "idProduct")).strip
        "/dev/#{File.basename(tty)}" if v == vid && p == pid
      end
    end

    def env(key) = ENV[key].to_s.empty? ? nil : ENV[key]

    def usb_host? = !FmrbBuildEnv.value("USB_HOST", CORE).to_s.empty?

    def remote_usb
      require_relative "../fmrb_remote_usb"
      FmrbRemoteUsb
    end

    # The board's line: PORT= first, then a port here with its VID:PID, then
    # a local board on the USB host. nil when none and not required.
    def locate(t, required: true)
      return Where.new(env("PORT"), nil) if env("PORT")
      return Where.new(nil, host_board(t)) if env("BUSID") && usb_host?
      found = ports_for(t.serial[:usb])
      if found.size > 1
        raise "#{t.firmware}: #{found.join(', ')} all have USB #{t.serial[:usb]}; say which with PORT="
      end
      return Where.new(found.first, nil) if found.size == 1
      busid = usb_host? ? host_board(t) : nil
      return Where.new(nil, busid) if busid
      return nil unless required
      raise "#{t.firmware}: no serial port with USB #{t.serial[:usb]} here " \
            "(attached to WSL? `rake attach`#{usb_host? ? '; or keep it local on the USB host PC: rake remote:local BUSID=' : ''})"
    end

    # The bus id of the local board on the USB host that is t: BUSID= when
    # given (it must be local there), else the one local board with t's
    # VID:PID and chip. nil when there is none.
    def host_board(t)
      boards = remote_usb.host_boards
      sel = env("BUSID")
      if sel
        b = boards.find { |x| x["busid"] == sel } or raise "BUSID=#{sel}: no such board on the USB host PC"
        raise "BUSID=#{sel} is lent over usbip, not local: rake remote:local BUSID=#{sel}" unless b["mode"] == "local"
        if b["chip"] && t.serial[:chip] && b["chip"] != t.serial[:chip]
          raise "BUSID=#{sel} is an #{b['chip']}, #{t.firmware} an #{t.serial[:chip]}"
        end
        return sel
      end
      fit = boards.select do |b|
        b["mode"] == "local" && b["vidpid"] == t.serial[:usb].downcase &&
          (b["chip"].nil? || t.serial[:chip].nil? || b["chip"] == t.serial[:chip])
      end
      return nil if fit.empty?
      return fit.first["busid"] if fit.size == 1
      raise "#{t.firmware}: #{fit.size} local boards on the USB host PC fit (#{fit.map { |b| b['busid'] }.join(', ')}); " \
            "name one with BUSID="
    rescue remote_usb::Error => e
      raise "USB host PC: #{e.message}"
    end

    # The last line of the host's logs of the board (its standing capture)
    # that matches pattern, or nil.
    def host_last_line(busid, pattern)
      out = remote_usb.hx("last-line", busid, pattern).lines.last&.chomp
      out.nil? || out.empty? ? nil : out
    end

    def host_capture_running?(busid)
      require "json"
      JSON.parse(remote_usb.hx("capture-status", busid).lines.last)["running"] == true
    end

    def host_capture(action, busid)
      remote_usb.hx("capture-#{action}", busid)
    end

    # The host half's output read as it comes. finish closes its stdin, which
    # makes the host half stop; close kills what has not stopped by then.
    class Pipe
      def initialize(args, err)
        @io = BoardLink.remote_usb.hx_pipe(*args, err: err)
      end

      # New bytes, "" when nothing came yet, nil at the end.
      def read
        @io.read_nonblock(65_536)
      rescue IO::WaitReadable
        ""
      rescue EOFError, IOError
        nil
      end

      def finish
        @io.close_write unless @io.closed?
      rescue IOError
        nil
      end

      # What still comes until the end (at most wait seconds), then closed.
      def drain(wait: 10)
        finish
        rest = +""
        deadline = Process.clock_gettime(Process::CLOCK_MONOTONIC) + wait
        while Process.clock_gettime(Process::CLOCK_MONOTONIC) < deadline
          chunk = read
          break if chunk.nil?
          rest << chunk
          sleep 0.05 if chunk.empty?
        end
        close
        rest
      end

      def close
        return if @io.closed?
        Process.kill("TERM", @io.pid) if Process.waitpid(@io.pid, Process::WNOHANG).nil?
      rescue SystemCallError
        nil
      ensure
        @io.close rescue nil
      end
    end

    # A capture of its own on the USB host, from a reset (rts) or from
    # opening the port (open), as a Pipe.
    def stream(busid, reset:, baud:, secs:, err:)
      Pipe.new(["stream", busid, *("--reset" if reset == "rts"), "--baud", baud, "--secs", secs], err)
    end

    # The standing capture's log on the USB host copied into file as it grows
    # (from its end now), by a thread. Starts that capture (no reset) when it
    # is not running and stops it again in stop.
    class Follow
      # started: this run opened the capture (none was running). Opening the
      # port may reset the board even without a reset asked for: a CDC-ACM
      # bridge (the CH343 of the P4-Nano) gets DTR and RTS raised by the
      # host's driver when the port opens.
      attr_reader :file, :started

      def initialize(busid, file, err)
        @busid = busid
        @file = file
        @started = !BoardLink.host_capture_running?(busid)
        BoardLink.host_capture("start", busid) if @started
        FileUtils.mkdir_p(File.dirname(file))
        File.write(file, "")
        @pipe = Pipe.new(["follow", busid], err)
        @out = File.open(file, "ab")
        @thread = Thread.new do
          loop do
            chunk = @pipe.read
            break if chunk.nil?
            if chunk.empty?
              sleep 0.05
            else
              @out.write(chunk)
              @out.flush
            end
          end
        end
      end

      def stop
        return unless @pipe
        @pipe.finish
        @thread.join(10)
        @thread.kill
        @pipe.close
        @out.close
        @pipe = nil
        BoardLink.host_capture("stop", @busid) if @started
      rescue StandardError
        nil
      end
    end
  end
end
