# Debugger sample app
#
# A small app made for exercising the remote debugger (doc/vm_remote_debug_*):
# it ticks continuously, calls through a 3-level method chain, and keeps
# locals of every basic type in scope so breakpoints, stepping, stack traces
# and the variables pane all have something to show.
#
# Suggested breakpoints (marked BP-1..BP-4 below):
#   BP-1  on_update       - hits every 200ms; watch @tick grow per continue
#   BP-2  compute         - one local of each type; try step in/over/out here
#   BP-3  helper_double   - deepest frame; check the call stack, then step out
#   BP-4  on_event        - hits only when you click inside the window
#
# The window keeps drawing tick/total while running, so a parked (stopped)
# VM is immediately visible: the numbers freeze, the rest of the desktop
# keeps moving.

class DbgSampleApp < FmrbApp
  def on_create
    @tick = 0
    @total = 0
    @phase = :odd
    @last_click = "(none)"
    draw_screen
  end

  def on_update
    @tick += 1                                # BP-1: periodic hit
    value = compute(@tick)
    @total += value
    @phase = (@tick % 2 == 0) ? :even : :odd
    draw_screen if @tick % 5 == 0
    200
  end

  def on_event(ev)
    return unless ev[:type] == :mouse_up
    x = ev[:x]
    y = ev[:y]
    @last_click = "(#{x},#{y})"               # BP-4: click inside the window
    draw_screen
  end

  private

  # Stack: on_update -> compute -> helper_double. Locals cover every type
  # the variables pane formats (Integer/Float/String/Symbol/bool/nil/
  # Array/Hash/Object).
  def compute(n)
    doubled  = helper_double(n)
    ratio    = doubled / 3.0
    label    = "tick=#{n}"
    tag      = :sample
    flag     = (doubled % 4 == 0)
    nothing  = nil
    items    = [n, doubled, label]
    info     = { "n" => n, "doubled" => doubled }
    long_txt = "0123456789" * 10
    result   = doubled + items.size           # BP-2: inspect the locals above
    result
  end

  def helper_double(n)
    m = n * 2                                 # BP-3: deepest frame; step out
    m
  end

  # FmrbUI labels hold the lines: draw_screen only changes their texts, and
  # flush redraws the ones that changed and presents. They are made on the
  # first draw rather than in on_create so the lines above keep the numbers
  # the debugger test stops at (BP_LINE in test/dbg_e1_test.app.rb).
  def build_ui
    @ui = FmrbUI.new(self)
    @ui.label(:title, 4, 4, 190, 8, "Debugger sample")
    @ui.label(:tick, 4, 18, 190, 8, "", color: theme_accent)
    @ui.label(:total, 4, 30, 190, 8, "", color: theme_accent)
    @ui.label(:phase, 4, 42, 190, 8, "", color: theme_border)
    @ui.label(:click, 4, 54, 190, 8, "")
    @ui.label(:hint, 4, 70, 190, 8, "Set BPs in dbg_sample.app.rb",
              color: theme_border)
    clear_user_area
  end

  def draw_screen
    return unless @gfx
    build_ui unless @ui
    @ui.set_text(:tick, "tick : #{@tick}")
    @ui.set_text(:total, "total: #{@total}")
    @ui.set_text(:phase, "phase: #{@phase}")
    @ui.set_text(:click, "click: #{@last_click}")
    @ui.flush
  end
end
