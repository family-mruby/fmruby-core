# An app that receives in a thread while it draws, without CRuby's libraries
# (doc/rack_server N14): it names Thread and Queue, not CRubyCompat, so the
# VM sets up mruby-task-thread and picoruby-fmrb-thread-io (the waits that
# let a thread run while it reads a socket) and not the compat gems.
#
# The thread connects to the host and port named in
# /home/thread_io_probe_host.txt ("host port") and reads lines with gets,
# handing each to the app through a Queue. Without the file it takes a line
# from its own clock every 500 ms (sleep in the thread). The app draws a
# clock and a count of frames every 100 ms and takes what the queue holds.
# Each step logs one line beginning `thread_io_probe:`:
#   fresh=..KB                         before naming Thread (after a GC)
#   started ..KB compat=false thread_io=true socket_wait=..
#                                      once the thread got its first line
#   got N "..."                        a line
#   with compat ..KB                   after naming CRubyCompat (5 lines in)
# It keeps running; kill it when done.
class ThreadIoProbeApp < FmrbApp
  HOST_FILE = "/home/thread_io_probe_host.txt"

  def on_create
    @step = 0
    @got = 0
    @frames = 0
    @t0 = Machine.board_millis
    @state = "starting"
  end

  def say(msg)
    Log.info("thread_io_probe: #{msg}")
    @state = msg
  end

  def used_kb
    GC.start
    FmrbApp.pool_used / 1024
  end

  # Whether the VM has the name now, without setting a lazy gem up for it
  def has?(name) = Object.__const_defined_at_boot?(name)

  def draw
    clear_user_area
    sec = (Machine.board_millis - @t0) / 1000.0
    @gfx.draw_text(4, 4, "thread io probe  t=#{sec.round(1)}s  frames=#{@frames}", theme_fg)
    @gfx.draw_text(4, 18, "got #{@got}", theme_fg)
    @gfx.draw_text(4, 32, @state.to_s[0, 50], theme_fg)
    @gfx.present
  end

  def start_reader
    target = File.exist?(HOST_FILE) ? File.read(HOST_FILE).split : nil
    inbox = Queue.new
    @inbox = inbox
    @reader = Thread.new do
      if target
        sock = TCPSocket.new(target[0], target[1].to_i)
        while (line = sock.gets)
          inbox << line.chomp
        end
        sock.close
        inbox << :closed
      else
        n = 0
        while true
          sleep 0.5
          n += 1
          inbox << "tick #{n}"
        end
      end
    end
    @reader.report_on_exception = false
  end

  def socket_wait?
    has?(:TCPSocket) && has?(:FmrbThreadIO) && TCPSocket.ancestors.include?(FmrbThreadIO::SocketWait)
  end

  def take_lines
    until @inbox.empty?
      line = @inbox.pop
      if line == :closed
        say("the sender closed the connection")
        next
      end
      @got += 1
      if @got == 1
        say("started #{used_kb}KB compat=#{has?(:CRubyCompat)} thread_io=#{has?(:FmrbThreadIO)} " \
            "socket_wait=#{socket_wait?} threads=#{Thread.list.size}")
      end
      say("got #{@got} #{line.inspect}")
      if @got == 5
        CRubyCompat
        say("with compat #{used_kb}KB")
      end
    end
  end

  def on_update
    @frames += 1
    case @step
    when 0
      say("fresh=#{used_kb}KB")
      start_reader
      @step = 1
    when 1
      begin
        take_lines
        unless @reader.alive?
          @reader.join
          say("reader ended")
          @step = 2
        end
      rescue Exception => e
        say("error #{e.class}: #{e.message}")
        @step = 2
      end
    end
    draw
    100
  end
end
