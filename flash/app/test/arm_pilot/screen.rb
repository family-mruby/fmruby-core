# The screen of /app/test/arm_pilot.app.rb: on the left the hand from above
# with its height beside it, or the six joints; on the right the buttons; two
# lines of state at the bottom. It is laid out for the size there is, from a
# window of 200x150 to 640x360. Only what changed is drawn.
class ArmPilotApp
  RED = 0xC0
  FORWARD_MM = 300     # what the picture shows from the arm's base,
  BACK_MM = 100
  SIDE_MM = 200
  HEIGHT_MM = 450

  # The widgets and the places for this size and this view.
  def lay_out
    w = @user_area_width
    h = @user_area_height
    @ts = w >= 560 && h >= 300 ? 2 : 1
    line = 10 * @ts
    top = 12 * @ts
    detach_ui(@ui) if @ui
    @ui = FmrbUI.new(self, text_size: @ts)
    column = w * 2 / 5
    column = 92 * @ts if column < 92 * @ts
    column = 120 * @ts if column > 120 * @ts
    x = w - column - 2
    q = 14 * @ts
    a = (column - q - 4) * 11 / 20
    @ui.toggle(:joints, x, 1, a, top, tr(:joints), on: !@hand)
    @ui.button(:full, x + a + 2, 1, column - q - 4 - a, top, tr(:full))
    @ui.toggle(:help, x + column - q, 1, q, top, "?", on: @help)
    @body_y = top + 3
    if @help
      @ui.button(:stop, 3, 1, x - 8, top, tr(:stop), accent: RED)
    else
      @ui.label(:name, 3, 1, x - 6, top, "")
      @state_y = h - 2 * line - 1
      @ui.label(:place, 3, @state_y, w - 6, line, "")
      @ui.label(:say, 3, @state_y + line, w - 6 - resize_corner, line, "")
      lay_out_buttons(x, column, @state_y - @body_y - 2)
      @box = [3, @body_y, x - 7, @state_y - @body_y - 2]
    end
    clear_user_area
    @gfx.set_text_size(@ts)
    @panel = nil
    @rows = []
    draw_help if @help
    draw_changes
    present_window
  end

  # Stop is as high as two and a half of the others.
  def lay_out_buttons(x, w, h)
    gap = 2
    unit = (h - 5 * gap) * 2 / 15
    y = @body_y
    tall = h - 5 * (unit + gap)
    @ui.button(:stop, x, y, w, tall, tr(:stop), text_size: @ts * 2, accent: RED)
    y += tall + gap
    @ui.button(:ready, x, y, w, unit, tr(:ready))
    y += unit + gap
    half = (w - gap) / 2
    @ui.button(:keep_a, x, y, half, unit, tr(:keep_a))
    @ui.button(:go_a, x + w - half, y, half, unit, tr(:go_a))
    y += unit + gap
    @ui.button(:keep_b, x, y, half, unit, tr(:keep_b))
    @ui.button(:go_b, x + w - half, y, half, unit, tr(:go_b))
    y += unit + gap
    @ui.button(:open, x, y, half, unit, tr(:open))
    @ui.button(:close, x + w - half, y, half, unit, tr(:close))
    y += unit + gap
    third = (w - 2 * gap) / 3
    @ui.toggle(:slow, x, y, third, unit, tr(:slow), group: :speed, on: @stick.gear == 0)
    @ui.toggle(:middle, x + third + gap, y, w - 2 * (third + gap), unit, tr(:middle), group: :speed, on: @stick.gear == 1)
    @ui.toggle(:fast, x + w - third, y, third, unit, tr(:fast), group: :speed, on: @stick.gear == 2)
    @ui.set_enabled(:go_a, !@places["A"].nil?)
    @ui.set_enabled(:go_b, !@places["B"].nil?)
  end

  def draw_changes
    drawn = false
    unless @help
      @ui.set_text(:name, name_text)
      @ui.set_text(:place, place_text)
      @ui.set_text(:say, say_text)
      drawn = @hand ? draw_hand : draw_joints
    end
    drawn = true if @ui.paint
    @gfx.present if drawn
  end

  # ------------------------------------------------------------ the words

  def name_text
    return @link.node.to_s if @arm.nil?
    @arms.size > 1 ? "#{@arm} (#{@arms.index(@arm) + 1}/#{@arms.size})" : @arm
  end

  def place_text
    t = @hand_st ? @hand_st["tool"] : nil
    g = @st ? @st["gripper"] : nil
    s = if t
          "#{tr(:forward)} #{(t[0] * 1000).round} #{tr(:left)} #{(t[1] * 1000).round} #{tr(:height)} #{(t[2] * 1000).round} mm"
        else
          "- mm"
        end
    g ? "#{s}  #{tr(:gripper)} #{g.round}" : s
  end

  def say_text
    unless @link.connected?
      return "#{tr(@link.state) || tr(:retrying)} #{@link.reason}"
    end
    return tr(:looking) if @arm.nil?
    if @st
      return @st["error"].to_s if @st["error"]
      return tr(:power_off) if @st["power"] == false
    end
    p = @hand_st ? @hand_st["plan"] : nil
    case p ? p["status"] : nil
    when "planning", "ready" then return tr(:planning)
    when "running"
      return tr(:moving) unless p["at"] && p["seconds"]
      return format("%s %.1f / %.1f s", tr(:moving), p["at"], p["seconds"])
    when "arriving" then return tr(:moving)
    end
    @note
  end

  def text(x, y, str, color)
    @gfx.draw_text_mixed(x, y, str, color)
  end

  def draw_help
    y = @body_y
    step = (@user_area_height - y - 2) / tr(:help).size
    step = 14 * @ts if step > 14 * @ts
    i = 0
    while i < tr(:help).size
      text(4, y, @gfx.fit_text(tr(:help)[i], @user_area_width - 8, "..", nil, :default), theme_fg)
      y += step
      i += 1
    end
  end

  # ------------------------------------------------------------ the joints

  def joint_row(i)
    a = @st ? @st["angles"] : nil
    return "J#{i + 1}     -" if a.nil?
    s = format("J%d%6.1f", i + 1, a[i])
    s += format(">%.1f", @target[i]) if @target && (@target[i] - a[i]).abs >= 0.1
    s
  end

  # The rows that changed; the last one is the range of the chosen joint.
  def draw_joints
    x, y, w, h = @box
    step = h / 7
    changed = false
    i = 0
    while i < 7
      chosen = i == @joint
      if i < 6
        row = "#{chosen ? '*' : ' '}#{joint_row(i)}"
      else
        r = @info ? @info["joints"][@joint] : nil
        row = r ? " #{r['min'].round}..#{r['max'].round}" : ""
      end
      if row != @rows[i]
        @rows[i] = row
        changed = true
        @gfx.fill_rect(x, y + i * step, w, step, chosen ? theme_accent : theme_bg)
        str = @gfx.fit_text(row[1, row.size].to_s, w - 4, "..", nil, :default)
        text(x + 2, y + i * step + (step - 8 * @ts) / 2, str, i < 6 ? theme_fg : theme_border)
      end
      i += 1
    end
    changed
  end

  # ------------------------------------------------------------ the hand

  # The desk from above, forward up, and beside it the height. The things and
  # the kept places are drawn again under the hand each time it moves: a few
  # lines, and no copy of the picture is kept.
  def draw_hand
    changed = false
    now = [@things, @marks["A"], @marks["B"]]
    if @panel != now
      @panel = now
      measure_panel
      x, y, w, h = @box
      @gfx.fill_rect(x, y, w, h, theme_bg)
      draw_desk
      @at = nil
      changed = true
    end
    t = @hand_st ? @hand_st["tool"] : nil
    return changed if t.nil?
    at = [map_x(t[1]), map_y(t[0]), bar_y(t[2]), @focused]
    return changed if at == @at
    r = 3 * @ts
    if @at
      @gfx.fill_rect(@at[0] - r, @at[1] - r, 2 * r + 1, 2 * r + 1, theme_bg)
      @gfx.fill_rect(@bar_x + 1, @at[2] - @ts, @bar_w - 2, 2 * @ts + 1, theme_bg)
      draw_desk
    end
    # Hollow while the keys go elsewhere.
    @gfx.fill_circle(at[0], at[1], r, RED)
    @gfx.fill_circle(at[0], at[1], r - @ts, theme_bg) unless @focused
    @gfx.fill_rect(@bar_x + 1, at[2] - @ts, @bar_w - 2, 2 * @ts + 1, RED)
    @at = at
    true
  end

  def measure_panel
    x, y, w, h = @box
    @bar_w = 11 * @ts
    @bar_x = x + w - @bar_w
    @map_w = w - @bar_w - 2
    # px in a metre
    @scale = [@map_w * 1000.0 / (2 * SIDE_MM), h * 1000.0 / (FORWARD_MM + BACK_MM)].min
    @base_x = x + @map_w / 2
    @base_y = y + ((h + (FORWARD_MM - BACK_MM) * @scale / 1000) / 2).to_i
  end

  # Places outside are shown at the edge.
  def within(v, low, high)
    v = v.round
    v = low if v < low
    v > high ? high : v
  end

  def map_x(left)
    m = 4 * @ts
    within(@base_x - left * @scale, @box[0] + m, @box[0] + @map_w - 1 - m)
  end

  def map_y(forward)
    m = 4 * @ts
    within(@base_y - forward * @scale, @box[1] + m, @box[1] + @box[3] - 1 - m)
  end

  def bar_y(up)
    m = 2 * @ts
    low = @box[1] + @box[3] - 1 - m
    within(low - up * 1000 * (@box[3] - 2 * m) / HEIGHT_MM, @box[1] + m, low)
  end

  def draw_desk
    x, y, w, h = @box
    @gfx.draw_line(x + 1, @base_y, x + @map_w - 2, @base_y, 0xDB)
    @gfx.draw_line(@base_x, y + 1, @base_x, y + h - 2, 0xDB)
    text(x + 3, y + 3, tr(:forward), theme_border)
    text(@bar_x + 2 * @ts, y + 3, tr(:height), theme_border)
    @gfx.fill_circle(@base_x, @base_y, 4 * @ts, theme_border)
    i = 0
    while i < @things.size
      draw_thing(@things[i])
      i += 1
    end
    draw_mark("A")
    draw_mark("B")
    @gfx.draw_rect(x, y, @map_w, h, theme_border)
    @gfx.draw_rect(@bar_x, y, @bar_w, h, theme_border)
  end

  def draw_mark(name)
    t = @marks[name]
    return if t.nil?
    text(map_x(t[1]) - 3 * @ts + 1, map_y(t[0]) - 4 * @ts, name, theme_fg)
    y = bar_y(t[2])
    @gfx.draw_line(@bar_x + 1, y, @bar_x + @bar_w - 2, y, theme_fg)
  end

  def draw_thing(thing)
    pos = thing["pos"]
    size = thing["size"]
    return if pos.nil? || size.nil?
    if thing["shape"] == "cylinder" || thing["shape"] == "sphere"
      r = (size[0] * @scale / 2).round
      @gfx.draw_circle(map_x(pos[1]), map_y(pos[0]), r < 2 ? 2 : r, theme_fg)
      return
    end
    q = thing["quat"]
    turn = q ? Math.atan2(2 * (q[0] * q[3] + q[1] * q[2]), 1 - 2 * (q[2] * q[2] + q[3] * q[3])) : 0.0
    c = Math.cos(turn)
    s = Math.sin(turn)
    a = size[0] / 2
    b = size[1] / 2
    dx = [a, a, -a, -a]
    dy = [b, -b, -b, b]
    px = []
    py = []
    i = 0
    while i < 4
      px << map_x(pos[1] + s * dx[i] + c * dy[i])
      py << map_y(pos[0] + c * dx[i] - s * dy[i])
      i += 1
    end
    i = 0
    while i < 4
      j = (i + 1) % 4
      @gfx.draw_line(px[i], py[i], px[j], py[j], theme_fg)
      i += 1
    end
  end
end
