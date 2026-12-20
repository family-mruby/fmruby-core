# Does the mqtt gem (a client of plain Ruby, put on the SD card) run in the
# VM? (doc/rack_server N7). It requires mqtt, connects to the broker named
# in /home/mqtt_probe_host.txt (port 1883; "localhost" without the file),
# subscribes to n7/to_dev, publishes "hello" on n7/from_dev, and then
# reads what comes on n7/to_dev from on_update: the gem reads the socket
# from a thread of its own, which this VM has not, so the app moves the
# socket along itself (receive_packet while the socket has data). After 3
# messages, or 30 s, it says "bye" and disconnects. Each step logs one line
# beginning `mqtt_probe:`. It keeps running when done, so that `ps` shows
# the VM's peak; kill it then.

# The VM has one thread. The gem starts its socket reader with Thread.new
# in connect; here that keeps the block and does not run it, and the app
# reads the socket itself (pump). Not in picoruby-cruby-compat: a
# Thread.new that never runs its block would be wrong for most libraries.
class Thread
  def initialize(*args, &block)
    @__probe_args = args
    @__probe_block = block
  end

  def alive? = !@__probe_block.nil?
  def kill = (@__probe_block = nil; self)
  def raise(*args) = Kernel.raise(*args)
end

class GemMqttProbeApp < FmrbApp
  HOST_FILE = "/home/mqtt_probe_host.txt"

  def on_create
    @step = 0
    @got = 0
  end

  def say(msg)
    Log.info("mqtt_probe: #{msg}")
  end

  def guard
    yield
  rescue Exception => e
    say("error #{e.class}: #{e.message} #{(e.backtrace || []).first(6).join(' | ')}")
    @step = 99
  end

  # What has arrived on the socket, read in this task: the gem's own reader
  # thread would do this
  def pump
    sock = @client.instance_variable_get(:@socket)
    while sock && sock.ready?
      @client.send(:receive_packet)
      sock = @client.instance_variable_get(:@socket)
    end
    # the keep-alive ping, also the reader thread's (receive_packet sends
    # it only after a packet)
    @client.send(:keep_alive!)
    until @client.queue_empty?
      topic, payload = @client.get
      @got += 1
      say("got #{topic} #{payload.inspect}")
    end
  end

  def on_update
    case @step
    when 0
      GC.start
      c0 = FmrbApp.pool_used
      ct = Machine.board_millis
      CRubyCompat
      GC.start
      say("compat ms=#{Machine.board_millis - ct} kept=#{(FmrbApp.pool_used - c0) / 1024}KB")
      before = FmrbApp.pool_used
      t0 = Machine.board_millis
      guard do
        require "mqtt"
        MQTT::Client
      end
      return 1000 if @step == 99
      t1 = Machine.board_millis
      after = FmrbApp.pool_used
      GC.start
      say("require ok #{MQTT::VERSION} ms=#{t1 - t0} used_before=#{before / 1024}KB " \
          "used_after=#{after / 1024}KB kept_after_gc=#{FmrbApp.pool_used / 1024}KB features=#{$LOADED_FEATURES.size}")
      @step = 1
    when 1
      host = File.exist?(HOST_FILE) ? File.read(HOST_FILE).strip : "localhost"
      guard do
        t0 = Machine.board_millis
        @client = MQTT::Client.new(host: host, port: 1883, client_id: "fmrb-n7-probe", keep_alive: 10)
        @client.connect
        t1 = Machine.board_millis
        @client.subscribe("n7/to_dev")
        @client.publish("n7/from_dev", "hello from the board")
        say("connected to #{host} in #{t1 - t0} ms, subscribed, published used=#{FmrbApp.pool_used / 1024}KB")
        @until = Machine.board_millis + 30000
        @step = 2
      end
    when 2
      guard do
        pump
        if @got >= 3 || Machine.board_millis > @until
          @client.publish("n7/from_dev", "bye (#{@got} received)")
          @client.disconnect
          say("done: #{@got} received, disconnected=#{!@client.connected?} used=#{FmrbApp.pool_used / 1024}KB")
          @step = 3
        end
      end
      return 50
    end
    200
  end
end
