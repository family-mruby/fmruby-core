# Step View: the reader of steps the regression's live run uses
# (test/regress/live/20_streams.rb, counterpart :steps). It took the place
# of walk_scroller, which moved to the store (doc/archive/launcher_curation L6).
#
# - Steps: subscribes to asterism/*/step/pedometer/step, the value the
#   step sensor app (step_sensor.app.rb here) or tools/imu/step_send.rb puts
#   for each step (steps = the sender's total). The first value of a sender
#   counts one step if it is a step; after that, the rise of its total.
# - Screen: the count, the mark (one every MARK_STEPS steps) and the last
#   sender. After the frame that shows a step it puts its progress on its
#   topic steps/progress (asterism/<ID>/stepview/steps/progress, type
#   PROGRESS_TYPE: count, mark, src, src_steps, ms), so a sender can time a
#   step from its put to the screen (step_send.rb --measure).
# - Network: FmrbAsterism::Link (node and router from FmrbAsterism.settings),
#   connecting again every 3 s; link_up subscribes after every connect.
# - Keys: r resets the count.

class StepViewApp < FmrbApp
  APP = "stepview"
  MARK_STEPS = 5
  MAX_BURST = 20
  PROGRESS_TYPE = "family-mruby/stepview.progress"
  PROGRESS_FIELDS = [["count", "int"], ["mark", "int"], ["src", "str"], ["src_steps", "int"], ["ms", "int"]]

  def on_create
    @count = 0
    @last_steps = {}
    @src = ""
    @ack = nil
    @sub = nil
    @progress = nil
    @dirty = true
    @link = ::FmrbAsterism::Link.new(self, APP, tag: "step_view", wifi_wait_ms: 0)
    render
    Log.info("step_view: node #{@link.node}, router #{@link.router}")
  end

  def on_destroy
    @link.close
  end

  def link_up(link)
    c = link.conn
    @sub = c.subscribe("*/step/pedometer/step", depth: 16) { |v, info| step_value(info.node, v) }
    c.define_type(PROGRESS_TYPE, PROGRESS_FIELDS, desc: "the count shown for a sender's steps")
    @progress = c.publish("steps/progress", type: PROGRESS_TYPE)
    @dirty = true
  end

  def link_down(link)
    @sub = nil
    @progress = nil
    @dirty = true
  end

  def step_value(src, v)
    src = src.to_s
    return unless v.is_a?(Hash)
    steps = v["steps"]
    return unless steps.is_a?(Integer)
    prev = @last_steps[src]
    @last_steps[src] = steps
    d = 0
    if prev.nil?
      d = 1 if v["event"] == "step"
    elsif steps > prev
      d = steps - prev
    end
    return if d <= 0
    d = MAX_BURST if d > MAX_BURST
    @count += d
    @src = src
    @ack = [src, steps]
    @dirty = true
  end

  def mark
    @count / MARK_STEPS
  end

  def render
    clear_user_area
    fg = theme_fg
    @gfx.draw_text(4, 4, "steps #{@count}", fg)
    @gfx.draw_text(4, 16, "mark #{mark}", fg)
    @gfx.draw_text(4, 28, @src.empty? ? "-" : @src, fg)
    @gfx.draw_text(4, 40, @link.connected? ? "connected" : @link.state.to_s, fg)
    @gfx.present
    @dirty = false
  end

  def put_progress
    a = @ack
    @ack = nil
    return unless a && @link.connected? && @progress
    @progress.put({ "count" => @count, "mark" => mark, "src" => a[0], "src_steps" => a[1],
                    "ms" => Machine.board_millis })
  rescue => e
    Log.warn("step_view: progress put: #{e.message}")
  end

  def on_event(ev)
    return unless ev[:type] == :key_down
    return unless ev[:scancode] == 0x15 # r
    @count = 0
    @last_steps = {}
    @dirty = true
  end

  def on_update
    @link.update
    render if @dirty
    put_progress if @ack
    50
  end
end
