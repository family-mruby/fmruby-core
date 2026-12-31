# Works out where a mouse's report keeps X, Y, the buttons and the wheel, from
# the raw reports of one movement or one button at a time. Plain Ruby with no
# drawing and no messages in it (test/hid_inspector/run.rb runs it on a PC).
#
# X and Y are found by trying the layouts mice use (two neighbours of 8, 12 or
# 16 bits, X on a byte boundary) at every place of the report. The right one is
# where X is large and Y small while the mouse goes left and right, and the
# other way round while it goes up and down, and where the lowest bit of both
# moves (a place that starts too early has a still bit there, and its values
# look large). A button is a bit that no movement
# ever set. Places are counted in bits of the whole report, the Report ID
# included; the entry for hid_devices.toml counts from after it.
class MouseDetect
  SIZES = [8, 12, 16]
  EACH_WAY = 10       # reports to have in each direction
  MIN_SCORE = 1.5

  attr_reader :id, :len, :x, :y, :left, :right, :middle, :wheel, :wheel_value

  # id: the Report ID, or nil. len: the report's bytes, the ID included.
  def initialize(id, len)
    @id = id
    @len = len
    @first = id ? 1 : 0
    start_moves
  end

  def mine?(r)
    return false if r.length == 0
    @id.nil? || r[0] == @id
  end

  # ---- X and Y ----

  def start_moves
    @x = nil
    @y = nil
    @left = nil
    @right = nil
    @middle = nil
    @wheel = nil
    @wheel_value = 0
    @ever = Array.new(@len, 0)
    @last = nil
    @off = []
    @size = []
    b = @first
    while b < @len
      i = 0
      while i < SIZES.length
        if b * 8 + SIZES[i] * 2 <= @len * 8
          @off << b * 8
          @size << SIZES[i]
        end
        i += 1
      end
      b += 1
    end
    @sum = [Array.new(@off.length * 2, 0), Array.new(@off.length * 2, 0)]
    @odd = [Array.new(@off.length, 0), Array.new(@off.length, 0)]
    @n = [0, 0]
    start_axis(0)
  end

  # axis 0: left and right, 1: up and down
  def start_axis(axis)
    sums = @sum[axis]
    i = 0
    while i < sums.length
      sums[i] = 0
      i += 1
    end
    @n[axis] = 0
    @odd[axis] = Array.new(@off.length, 0)
    @plus = Array.new(@off.length, 0)
    @minus = Array.new(@off.length, 0)
    @progress = 0
  end

  # One report of a movement along axis. Returns how far this step is, 0..100.
  def move(axis, r)
    return @progress unless mine?(r)
    @last = r
    i = 0
    while i < @len
      @ever[i] = @ever[i] | (r[i] || 0)
      i += 1
    end
    @n[axis] += 1
    sums = @sum[axis]
    odd = @odd[axis]
    best = 0
    i = 0
    while i < @off.length
      vx = value(r, @off[i], @size[i])
      vy = value(r, @off[i] + @size[i], @size[i])
      ax = vx < 0 ? -vx : vx
      ay = vy < 0 ? -vy : vy
      sums[i * 2] += ax
      sums[i * 2 + 1] += ay
      v = axis == 0 ? vx : vy
      odd[i] += v & 1
      if axis == 0 ? ax > ay : ay > ax
        v > 0 ? @plus[i] += 1 : @minus[i] += 1
      end
      got = cap(@plus[i]) + cap(@minus[i])
      best = got if got > best
      i += 1
    end
    @progress = best * 100 / (EACH_WAY * 2)
  end

  def cap(n)
    n > EACH_WAY ? EACH_WAY : n
  end

  # After both movements. false when no layout explains them.
  def settle_axes
    best = MIN_SCORE
    at = nil
    i = 0
    while i < @off.length
      a = @sum[0][i * 2].to_f / (@sum[0][i * 2 + 1] + @n[0] + 1)
      b = @sum[1][i * 2 + 1].to_f / (@sum[1][i * 2] + @n[1] + 1)
      a = b if b < a
      if a > best && @odd[0][i] * 8 > @n[0] && @odd[1][i] * 8 > @n[1]
        best = a
        at = i
      end
      i += 1
    end
    return false unless at
    @x = [@off[at], @size[at]]
    @y = [@off[at] + @size[at], @size[at]]
    # A click or a turn of the wheel during the movements is no movement.
    i = 0
    while i < @len
      @ever[i] = @last[i] || 0 unless axis_byte?(i)
      i += 1
    end
    true
  end

  def axis_byte?(b)
    return false unless @x
    b >= @x[0] / 8 && b <= (@y[0] + @y[1] - 1) / 8
  end

  def value(r, bit, size)
    b = bit / 8
    lo = r[b] || 0
    hi = r[b + 1] || 0
    if size == 8
      v = lo
    elsif size == 16
      v = lo | (hi << 8)
    elsif bit % 8 == 0
      v = lo | ((hi & 15) << 8)
    else
      v = (lo >> 4) | (hi << 4)
    end
    v >= (1 << (size - 1)) ? v - (1 << size) : v
  end

  # ---- buttons and wheel ----

  # The button which (:left, :right, :middle) is asked for. Returns :found,
  # :known (one that has been answered already) or nil.
  def button(which, r)
    return nil unless mine?(r)
    known = false
    b = @first
    while b < @len
      if !axis_byte?(b) && (which == :left || @left.nil? || b == @left / 8)
        bits = (r[b] || 0) & ~@ever[b] & 0xFF
        k = 0
        while k < 8
          if bits & (1 << k) != 0
            at = b * 8 + k
            if at == @left || at == @right || at == @middle
              known = true
            else
              set_button(which, at)
              return :found
            end
          end
          k += 1
        end
      end
      b += 1
    end
    known ? :known : nil
  end

  def set_button(which, at)
    case which
    when :left then @left = at
    when :right then @right = at
    when :middle then @middle = at
    end
  end

  def forget(which)
    which == :wheel ? @wheel = nil : set_button(which, nil)
  end

  def down?(r, bit)
    return false if bit.nil? || !mine?(r)
    (r[bit / 8] || 0) & (1 << (bit % 8)) != 0
  end

  def turn(r)
    return nil unless mine?(r)
    b = @first
    while b < @len
      if !axis_byte?(b) && @ever[b] == 0 && (r[b] || 0) != 0 && !button_byte?(b)
        @wheel = b * 8
        @wheel_value = value(r, @wheel, 8)
        return :found
      end
      b += 1
    end
    nil
  end

  def button_byte?(b)
    return true if @left && b == @left / 8
    return true if @right && b == @right / 8
    @middle && b == @middle / 8 ? true : false
  end

  # ---- the entry ----

  # The firmware reads the lowest three bits of the button field as left,
  # right and middle, and has no other order.
  def usable?
    return false unless @x && @left
    return false if @right && @right != @left + 1
    @middle.nil? || @middle == @left + 2
  end

  # The [[mouse]] entry. report_len is never written shorter than 8: the
  # firmware copies that much of a report, and a wheel further back would not
  # be seen the next time.
  def entry(vid, pid, report_protocol)
    skip = @first * 8
    n = @len - @first
    n = 8 if n < 8
    s = MouseEntry.head(vid, pid, report_protocol)
    s << sprintf("report_id = 0x%02X\n", @id) if @id
    s << "report_len = #{n}\n"
    s << "buttons = { offset = #{@left - skip}, size = 8, min = 0, max = 1, relative = false }\n"
    s << MouseEntry.axis("x", @x[0] - skip, @x[1])
    s << MouseEntry.axis("y", @y[0] - skip, @y[1])
    s << MouseEntry.axis("wheel", @wheel - skip, 8) if @wheel
    s
  end
end

# The [[mouse]] entries of hid_devices.toml, as text: the file's comments and
# the other entries stay as they are.
module MouseEntry
  MARK = "# Auto-generated by HID Inspector"

  def self.head(vid, pid, report_protocol)
    s = "#{MARK}\n[[mouse]]\n"
    s << sprintf("vid = 0x%04X\npid = 0x%04X\n", vid, pid)
    s << "name = \"HID Inspector %04X:%04X\"\n" % [vid, pid]
    s << "protocol = \"report\"\n" if report_protocol
    s
  end

  def self.axis(name, off, size)
    lim = 1 << (size - 1)
    "#{name} = { offset = #{off}, size = #{size}, min = #{1 - lim}, max = #{lim - 1}, relative = true }\n"
  end

  # Asks the mouse for its own format, where its wheel is. What that format is
  # shows only after the next boot, so the places here are the boot format's.
  def self.ask_native(vid, pid)
    head(vid, pid, true) + "report_len = 8\n" \
      "buttons = { offset = 0, size = 8, min = 0, max = 1, relative = false }\n" +
      axis("x", 8, 8) + axis("y", 16, 8)
  end

  # The value of "key = value" in a line, or nil.
  def self.value_of(line, key)
    s = line.strip
    return nil unless s.start_with?(key)
    i = s.index("=")
    return nil if i.nil? || s[0, i].strip != key
    s[i + 1, s.length].strip
  end

  def self.number(text)
    text.start_with?("0x") || text.start_with?("0X") ? text[2, 8].to_i(16) : text.to_i
  end

  # The first entry for the device (the one the firmware takes): [the line it
  # starts on, the line after its last, made here?, protocol = "report"?], or nil.
  def self.find(lines, vid, pid)
    i = 0
    while i < lines.length
      if lines[i].strip == "[[mouse]]"
        j = i + 1
        v = p = -1
        native = false
        while j < lines.length
          s = lines[j].strip
          break if s == "" || s.start_with?("#") || s.start_with?("[[")
          t = value_of(s, "vid")
          v = number(t) if t
          t = value_of(s, "pid")
          p = number(t) if t
          t = value_of(s, "protocol")
          native = true if t && t.start_with?("\"report\"")
          j += 1
        end
        if v == vid && p == pid
          own = i > 0 && lines[i - 1].strip == MARK
          return [own ? i - 1 : i, j, own, native]
        end
        i = j
      else
        i += 1
      end
    end
    nil
  end

  # Without the entry made here for the device. Another one stays.
  def self.remove(text, vid, pid)
    lines = text.split("\n")
    at = find(lines, vid, pid)
    return text if at.nil? || !at[2]
    to = at[1]
    to += 1 if to < lines.length && lines[to].strip == ""
    out = lines[0, at[0]] + lines[to, lines.length]
    out.join("\n") + "\n"
  end

  # With entry in front of all the others, as the first one that fits is taken.
  # Takes the place of an entry made here for the same device.
  def self.put(text, vid, pid, entry)
    lines = remove(text, vid, pid).split("\n")
    i = 0
    while i < lines.length && !lines[i].strip.start_with?("[[")
      i += 1
    end
    while i > 0 && i < lines.length && lines[i - 1].strip.start_with?("#")
      i -= 1
    end
    head = lines[0, i].join("\n")
    head << "\n" unless head == ""
    head << "\n" if i >= lines.length && head != "" && lines[i - 1].strip != ""
    tail = (lines[i, lines.length] || []).join("\n")
    out = head + entry
    out << "\n" << tail << "\n" unless tail == ""
    out
  end
end
