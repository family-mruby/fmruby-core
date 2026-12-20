# Does the mqtt gem (a client of plain Ruby, put on the SD card) run in the
# VM as it is used on a PC? (doc/rack_server N7, N10). It requires mqtt and
# starts a thread that does what the gem's README does:
#
#   MQTT::Client.connect(host) do |c|
#     c.subscribe("n10/to_dev")
#     c.get { |topic, message| ... }
#   end
#
# The gem reads the socket from a thread of its own (Thread.new in connect),
# which is a Task of this VM (mruby-task-thread). The app itself goes on
# drawing a clock and a count of frames, takes what the thread received from
# a Queue, and publishes on n10/from_dev every PUBLISH_MS from on_update.
# The broker is named in /home/mqtt_probe_host.txt (port 1883; "localhost"
# without the file). When the connection ends (the broker stops), the
# exception the gem raises in the thread that connected ends that thread,
# and the app reads it with join. Each step logs one line beginning
# `mqtt_probe:`. It keeps running; kill it when done.
class GemMqttProbeApp < FmrbApp
  HOST_FILE = "/home/mqtt_probe_host.txt"
  PUBLISH_MS = 5000

  def on_create
    @step = 0
    @got = 0
    @sent = 0
    @frames = 0
    @t0 = Machine.board_millis
    @state = "starting"
  end

  def say(msg)
    Log.info("mqtt_probe: #{msg}")
    @state = msg
  end

  def guard
    yield
  rescue Exception => e
    say("error #{e.class}: #{e.message} #{(e.backtrace || []).first(6).join(' | ')}")
    @step = 99
  end

  def draw
    clear_user_area
    sec = (Machine.board_millis - @t0) / 1000.0
    @gfx.draw_text(4, 4, "mqtt probe  t=#{sec.round(1)}s  frames=#{@frames}", theme_fg)
    @gfx.draw_text(4, 18, "got #{@got}  sent #{@sent}", theme_fg)
    @gfx.draw_text(4, 32, @state.to_s[0, 50], theme_fg)
    @gfx.present
  end

  def start_reader(host)
    @inbox = Queue.new
    inbox = @inbox
    me = self
    @reader = Thread.new do
      MQTT::Client.connect(host: host, port: 1883, client_id: "fmrb-n10-probe", keep_alive: 10) do |c|
        me.instance_variable_set(:@client, c)
        c.subscribe("n10/to_dev")
        inbox << [:connected, nil]
        c.get { |topic, message| inbox << [topic, message] }
      end
    end
    @reader.report_on_exception = false
  end

  def on_update
    @frames += 1
    case @step
    when 0
      guard do
        t0 = Machine.board_millis
        require "mqtt"
        MQTT::Client
        say("require ok #{MQTT::VERSION} ms=#{Machine.board_millis - t0} used=#{FmrbApp.pool_used / 1024}KB")
        host = File.exist?(HOST_FILE) ? File.read(HOST_FILE).strip : "localhost"
        start_reader(host)
        @next_pub = Machine.board_millis + PUBLISH_MS
        @step = 1
      end
    when 1
      guard do
        until @inbox.empty?
          topic, message = @inbox.pop
          if topic == :connected
            say("connected, subscribed used=#{FmrbApp.pool_used / 1024}KB threads=#{Thread.list.size}")
          else
            @got += 1
            say("got #{topic} #{message.inspect}")
          end
        end
        if @client && @reader.alive? && Machine.board_millis >= @next_pub
          @sent += 1
          @client.publish("n10/from_dev", "tick #{@sent} frames=#{@frames}")
          @next_pub = Machine.board_millis + PUBLISH_MS
        end
        unless @reader.alive?
          begin
            @reader.join
            say("reader ended without an exception")
          rescue Exception => e
            say("parent got #{e.class}: #{e.message}")
          end
          @step = 2
        end
      end
    end
    draw
    100
  end
end
