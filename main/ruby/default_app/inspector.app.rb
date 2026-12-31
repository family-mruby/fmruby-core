# HID Inspector
#   Checks a USB mouse by asking for one movement or one button at a time, and
#   writes a [[mouse]] entry of /etc/hid_devices.toml when the system does not
#   read the mouse correctly. The mouse may not work at all, so nothing here is
#   clicked: a step goes on by itself when the mouse has answered, and the rest
#   is on the keyboard.
#
#   Each answer is shown twice: where it is in the mouse's report
#   (inspector/mouse_detect.rb works that out), and whether the system passed
#   the same movement or button on to this app.
#
#   The first screen lists every USB input device with its latest report, which
#   is also the way to look at the raw bytes of a gamepad.
#
#   Raw reports arrive via on_control (cmd "hid_raw") once subscribed through
#   FmrbApp.hid_raw_subscribe(slot).

class InspectorApp < FmrbApp
  TOML_PATH = "/etc/hid_devices.toml"
  STEPS = [:find, :h, :v, :left, :right, :middle, :wheel]
  FIND_REPORTS = 8      # changing reports that make a mouse the one to check
  STILL_MS = 400        # no change for this long: the mouse stands still
  SAME_MS = 700         # a report and the system's event this close are one press
  COL_ASK  = 0xE8       # what to do now
  COL_OK   = 0x14
  COL_BAD  = 0xC0

  def on_create
    @slots = {}
    @looked = -10_000
    @mode = :ask          # :ask, :done, :native (a question), :saved
    begin_check
    look
    draw
  end

  def on_resize(_w, _h)
    @dirty = true
  end

  def on_destroy
    leave_slots
  end

  def on_suspend
    leave_slots
  end

  def on_resume
    @looked = -10_000
    @dirty = true
  end

  def on_update
    look if now - @looked > 1000
    if @wait_still && now - @moved_at > STILL_MS
      @wait_still = false
      @last_x = nil
      @dirty = true
    end
    if @dirty
      @dirty = false
      draw
    end
    80
  end

  def now
    Machine.board_millis
  end

  # A sentence in the language shown.
  def tr(en, ja)
    @ja = FmrbI18n.lang == "ja" if @ja.nil?
    @ja ? ja : en
  end

  # ---- devices ----

  # Every device is read, so that the mouse to check is the one that is moved.
  def look
    @looked = now
    found = {}
    list = FmrbApp.usb_devices || []
    i = 0
    while i < list.length
      d = list[i]
      s = @slots[d[:slot]]
      if s.nil? || s[:vid] != d[:vid] || s[:pid] != d[:pid]
        # Back after a suspend, or plugged in again: the one being checked.
        if @mouse && @mouse[:slot] == d[:slot] && @mouse[:vid] == d[:vid] && @mouse[:pid] == d[:pid]
          s = @mouse
        else
          s = { slot: d[:slot], vid: d[:vid], pid: d[:pid], type: d[:type].to_s, raw: nil, n: 0, len: 0, ids: {} }
        end
        FmrbApp.hid_raw_subscribe(d[:slot])
        @dirty = true
      end
      found[d[:slot]] = s
      i += 1
    end
    @dirty = true if found.length != @slots.length
    @slots = found
    # Unplugged while it is asked about: start again with whatever comes.
    if @mouse && @slots[@mouse[:slot]] != @mouse && @mode == :ask
      begin_check
      @note = tr("The mouse was unplugged.", "マウスが外れました")
    end
  end

  def leave_slots
    k = @slots.keys
    i = 0
    while i < k.length
      FmrbApp.hid_raw_unsubscribe(k[i])
      i += 1
    end
    @slots = {}
  end

  def on_control(msg)
    return unless msg["cmd"] == "hid_raw"
    s = @slots[msg["slot"]]
    r = msg["data"]
    return if s.nil? || !r.is_a?(Array) || r.length == 0
    changed = s[:raw] != r
    s[:raw] = r
    s[:len] = r.length if r.length > s[:len]
    @moved_at = now if changed
    @dirty = true
    if @step == 0 && @mode == :ask
      find(s, r) if changed
    elsif @mouse && s[:slot] == @mouse[:slot]
      report(r)
    end
  end

  # ---- the steps ----

  def begin_check
    @mode = :ask
    @step = 0
    @mouse = nil
    @detect = nil
    @got = {}             # step => true, once answered
    @os = {}              # step => did the system pass it on
    @note = ""
    @progress = 0
    @let_go = nil
    @wait_still = false
    @moved_at = 0
    @taken = nil
    @taken_at = 0
    @heard = {}           # the system's button or wheel event => when
    @last_x = nil
    @moved_x = 0
    @moved_y = 0
    @dot_x = 0
    @dot_y = 0
    k = @slots.keys
    i = 0
    while i < k.length
      @slots[k[i]][:n] = 0
      @slots[k[i]][:ids] = {}
      i += 1
    end
    @dirty = true
  end

  def find(s, r)
    return if s[:type] == "KBD" || s[:type] == "GAMEPAD"
    s[:n] += 1
    s[:ids][r[0]] = (s[:ids][r[0]] || 0) + 1
    return if s[:n] < FIND_REPORTS
    # The first byte of a moving mouse is 0 (no button is held) or its Report ID.
    id = 0
    best = 0
    k = s[:ids].keys
    i = 0
    while i < k.length
      if s[:ids][k[i]] > best
        best = s[:ids][k[i]]
        id = k[i]
      end
      i += 1
    end
    @mouse = s
    @detect = MouseDetect.new(id == 0 ? nil : id, s[:len])
    Log.info("HID Inspector: mouse #{device_name(s)} slot #{s[:slot]} id #{id} len #{s[:len]}")
    start_step(1)
  end

  def start_step(n)
    @step = n
    @progress = 0
    @moved_x = 0
    @moved_y = 0
    @last_x = nil
    @dirty = true
    id = STEPS[n]
    # The movement of the step before goes on for a moment; it must not count
    # as this one's.
    @wait_still = n < 4
    @moved_at = now
    if n >= STEPS.length
      finish
    elsif id == :h
      @detect.start_moves
    elsif id == :v
      @detect.start_axis(1)
    end
  end

  def report(r)
    if @mode != :ask
      trace(r)
      return
    end
    return if @wait_still
    if @let_go
      return if @detect.down?(r, @let_go)
      @let_go = nil
    end
    id = STEPS[@step]
    case id
    when :h, :v then moved(id, r)
    when :left, :right, :middle then pressed(id, r)
    when :wheel then take(:wheel) if @detect.turn(r) == :found
    end
  end

  def moved(id, r)
    # A mouse whose reports were cut short by an earlier, shorter one.
    if r.length > @detect.len && @detect.mine?(r)
      @detect = MouseDetect.new(@detect.id, r.length)
      start_step(1)
    end
    @progress = @detect.move(id == :h ? 0 : 1, r)
    return if @progress < 100
    @os[id] = id == :h ? @moved_x > @moved_y && @moved_x > 20 : @moved_y > @moved_x && @moved_y > 20
    @got[id] = true
    if id == :h
      @note = ""
      start_step(2)
    elsif @detect.settle_axes
      log_step(:h, @detect.x)
      log_step(:v, @detect.y)
      start_step(3)
    else
      Log.info("HID Inspector: X and Y not told apart")
      @got = {}
      start_step(1)
      @note = tr("Left-right and up-down could not be told apart. Once more.",
                 "左右と上下を見分けられませんでした。もう一度お願いします")
    end
  end

  def pressed(id, r)
    got = @detect.button(id, r)
    if got == :found
      @let_go = place(id)
      take(id)
    elsif got == :known
      @note = tr("That button has been checked already.", "そのボタンは確認済みです")
    end
  end

  def place(id)
    case id
    when :left then @detect.left
    when :right then @detect.right
    when :middle then @detect.middle
    when :wheel then @detect.wheel
    end
  end

  def take(id)
    @got[id] = true
    @taken = id
    @taken_at = now
    at = @heard[expected(id)]
    @os[id] = at ? now - at < SAME_MS : false
    @note = ""
    log_step(id, place(id))
    start_step(@step + 1)
  end

  def log_step(id, where)
    Log.info("HID Inspector: #{id} #{where} raw #{hex(@mouse[:raw])}")
  end

  def finish
    @mode = :done
    @note = ""
    @entry = MouseEntry.find(read_toml.split("\n"), @mouse[:vid], @mouse[:pid])
  end

  # What the system calls it: the buttons are 1 left, 2 middle, 3 right.
  def expected(id)
    case id
    when :left then 1
    when :right then 3
    when :middle then 2
    else 0
    end
  end

  # The system's own event (a button's number, 0 for the wheel). It comes just
  # before the report of the same press or just after it.
  def system_event(what)
    @heard[what] = now
    @os[@taken] = true if @taken && expected(@taken) == what && now - @taken_at < SAME_MS
    @dirty = true
  end

  # nil: not answered
  def os_ok?(id)
    @got[id] ? @os[id] : nil
  end

  def all_ok?
    i = 1
    while i < STEPS.length
      return false if os_ok?(STEPS[i]) == false
      i += 1
    end
    true
  end

  # Something the entry can put right: a skipped step alone is not a fault.
  def can_save?
    @detect.usable? && !all_ok?
  end

  # Three bytes without a wheel is what a mouse sends when the boot format was
  # asked for; its own format may have more.
  def can_ask_native?
    !@got[:wheel] && @detect.usable? && @detect.id.nil? && @detect.x == [8, 8] && !(@entry && @entry[3])
  end

  # ---- input ----

  def on_event(ev)
    case ev[:type]
    when :key_down then key(ev)
    when :mouse_down then system_event(ev[:button])
    when :mouse_wheel then system_event(0)
    when :mouse_move
      if @last_x && @mode == :ask && !@wait_still
        @moved_x += (ev[:x] - @last_x).abs
        @moved_y += (ev[:y] - @last_y).abs
      end
      @last_x = ev[:x]
      @last_y = ev[:y]
    end
  end

  def key(ev)
    code = ev[:scancode]
    if @mode == :native
      if code == FmrbConst::KEY_ENTER || code == FmrbConst::KEY_KP_ENTER
        save(MouseEntry.ask_native(@mouse[:vid], @mouse[:pid]))
      elsif code == FmrbConst::KEY_ESC
        @mode = :done
      end
    elsif code == FmrbConst::KEY_ESC
      stop
      return
    elsif @mode == :saved
      FmrbSystem.reboot if code == FmrbConst::KEY_R
    elsif code == FmrbConst::KEY_BACKSPACE
      back
    elsif @mode == :ask
      skip if code == FmrbConst::KEY_SPACE
    else
      done_key(code)
    end
    @dirty = true
  end

  def done_key(code)
    if code == FmrbConst::KEY_ENTER || code == FmrbConst::KEY_KP_ENTER
      begin_check
    elsif code == FmrbConst::KEY_S && can_save?
      save(@detect.entry(@mouse[:vid], @mouse[:pid], @entry && @entry[3]))
    elsif code == FmrbConst::KEY_W && can_ask_native?
      @mode = :native
    elsif code == FmrbConst::KEY_D && @entry && @entry[2]
      write_toml(MouseEntry.remove(read_toml, @mouse[:vid], @mouse[:pid]))
    end
  end

  # Without X and Y there is nothing to go on with, so those are not skipped.
  def skip
    return if @step < 3
    @let_go = nil
    @note = ""
    start_step(@step + 1)
    @wait_still = false
  end

  def back
    return if @step == 0
    @mode = :ask
    @let_go = nil
    @note = ""
    to = @step - 1
    # The two movements are judged together.
    to = 1 if to == 2
    i = to
    while i < STEPS.length
      @got.delete(STEPS[i])
      @os.delete(STEPS[i])
      @detect.forget(STEPS[i]) if i >= 3
      i += 1
    end
    @taken = nil
    to == 0 ? begin_check : start_step(to)
  end

  # ---- the file ----

  def read_toml
    text = ""
    begin
      File.open(TOML_PATH, "r") { |f| text = f.read || "" }
    rescue => e
      Log.warn("HID Inspector: cannot read #{TOML_PATH}: #{e.message}")
    end
    text
  end

  def save(entry)
    write_toml(MouseEntry.put(read_toml, @mouse[:vid], @mouse[:pid], entry))
  end

  def write_toml(text)
    File.open(TOML_PATH, "w") { |f| f.write(text) }
    @mode = :saved
    Log.info("HID Inspector: wrote #{TOML_PATH} for #{device_name(@mouse)}")
  rescue => e
    @mode = :done
    @note = tr("Not saved: ", "保存できませんでした: ") + e.message
    Log.error("HID Inspector: write failed: #{e.message}")
  end

  # ---- words ----

  def device_name(s)
    sprintf("%04X:%04X", s[:vid], s[:pid])
  end

  def hex(r)
    return "-" if r.nil?
    s = ""
    i = 0
    while i < r.length
      s << sprintf("%02X ", r[i])
      i += 1
    end
    s
  end

  def headline
    case @mode
    when :done
      return tr("The mouse is read correctly.", "マウスは正しく認識されています") if all_ok?
      return tr("Some of it does not reach the system.", "OS に正しく届いていない操作があります")
    when :native
      return tr("Use the wheel of this mouse?", "このマウスのホイールを使えるようにしますか")
    when :saved
      return tr("Saved. It takes effect after a reboot.", "保存しました。再起動すると反映されます")
    end
    return tr("Let go of the button", "ボタンから指を離してください") if @let_go
    return tr("Hold the mouse still", "マウスをいったん止めてください") if @wait_still
    case STEPS[@step]
    when :find
      n = mice
      n == 0 ? tr("No mouse found. Plug one in.", "マウスが見つかりません。接続してください") :
               tr("Move the mouse (press no button)", "マウスを動かしてください (ボタンは押さない)")
    when :h then tr("Move left and right, back and forth", "左右に何度も往復させてください")
    when :v then tr("Move up and down, back and forth", "上下 (奥と手前) に何度も往復させてください")
    when :left then tr("Press the left button", "左ボタンを押してください")
    when :right then tr("Press the right button", "右ボタンを押してください")
    when :middle then tr("Press the wheel (middle button)", "ホイールを押し込んでください (中ボタン)")
    when :wheel then tr("Turn the wheel away from you", "ホイールを奥へ回してください")
    end
  end

  def mice
    n = 0
    k = @slots.keys
    i = 0
    while i < k.length
      t = @slots[k[i]][:type]
      n += 1 if t != "KBD" && t != "GAMEPAD"
      i += 1
    end
    n
  end

  def label(id)
    case id
    when :h then tr("Left-right", "左右の動き")
    when :v then tr("Up-down", "上下の動き")
    when :left then tr("Left button", "左ボタン")
    when :right then tr("Right button", "右ボタン")
    when :middle then tr("Middle button", "中ボタン")
    when :wheel then tr("Wheel", "ホイール")
    end
  end

  # Where the answer is in the report, in bits.
  def where(id)
    return "" unless @got[id]
    if id == :h || id == :v
      f = id == :h ? @detect.x : @detect.y
      return "" unless f
      return "bit #{f[0]}-#{f[0] + f[1] - 1}"
    end
    b = place(id)
    return "" unless b
    id == :wheel ? "bit #{b}-#{b + 7}" : "bit #{b}"
  end

  def arrived(id, ok)
    return tr("system: NO", "OS に届かない") unless ok
    # Turned away from the user it should be positive.
    return tr("yes, reversed", "届いた (逆向き)") if id == :wheel && @detect.wheel_value < 0
    tr("system: yes", "OS に届いた")
  end

  # ---- picture ----

  def draw
    return unless @gfx
    w = @user_area_width
    h = @user_area_height
    clear_user_area
    font
    # Two rows of keys at the bottom, the report above them.
    foot = h - 30
    @gfx.draw_text(8, 6, headline, theme_fg)
    @gfx.draw_text(8, 22, @note, COL_BAD) if @note != ""
    if @mode == :ask && @step == 0
      draw_devices(8, 42, foot - 4)
    else
      ph = foot - 58
      ph = 170 if ph > 170
      pw = ph * 62 / 100
      draw_mouse(12, 40, pw, ph)
      x = pw + 34
      if @mode == :ask || @mode == :done
        draw_steps(x, 40, w - x)
      else
        draw_words(x, 44)
      end
      @gfx.draw_text(8, foot - 16, "#{device_name(@mouse)}  #{hex(@mouse[:raw])}", theme_border)
    end
    draw_keys(8, foot)
    present_window
  end

  def font
    @gfx.set_font(tr(:default, :ja), 12)
  end

  def draw_devices(x, y, bottom)
    k = @slots.keys
    i = 0
    while i < k.length && y + 30 <= bottom
      s = @slots[k[i]]
      @gfx.draw_text(x, y, "#{s[:type]}  #{device_name(s)}", theme_fg)
      @gfx.draw_text(x + 12, y + 14, hex(s[:raw]), theme_border)
      y += 32
      i += 1
    end
  end

  def draw_steps(x, y, w)
    second = x + tr(92, 72)
    third = second + 66
    i = 1
    while i < STEPS.length
      id = STEPS[i]
      cur = @mode == :ask && i == @step
      ok = os_ok?(id)
      @gfx.fill_rect(x - 8, y, 4, 12, COL_ASK) if cur
      @gfx.draw_text(x, y, label(id), @got[id] || cur ? theme_fg : theme_border)
      if cur && i < 3
        @gfx.draw_rect(second, y + 2, 100, 8, theme_border)
        @gfx.fill_rect(second, y + 2, @progress, 8, COL_ASK)
      elsif @got[id]
        @gfx.draw_text(second, y, where(id), theme_fg)
        @gfx.draw_text(third, y, arrived(id, ok), ok ? COL_OK : COL_BAD)
      elsif i < @step
        @gfx.draw_text(second, y, tr("no answer", "反応なし"), theme_border)
      end
      y += 15
      i += 1
    end
    return if @mode != :done
    if !@detect.usable?
      t = tr("This order of buttons has no entry form.", "このボタンの並びは登録できません")
    elsif can_save?
      t = tr("S writes an entry for this mouse.", "S でこのマウスの配置を登録します")
    elsif @got[:wheel]
      t = tr("Nothing to register.", "登録は不要です")
    else
      t = tr("No wheel data in the reports.", "ホイールのデータは届いていません")
    end
    @gfx.draw_text(x, y + 4, t, theme_fg)
  end

  def draw_words(x, y)
    if @mode == :native
      a = [tr("The mouse is asked for its own format,", "マウス本来の形式でデータを送るように"),
           tr("which has the wheel. After the reboot the", "設定します。再起動の後、カーソルが"),
           tr("cursor may move wrongly until this check", "正しく動かないことがあるので、この確認を"),
           tr("is done once more (key I on the desktop).", "もう一度行ってください (デスクトップで I)")]
    else
      a = [tr("Then do this check once more", "再起動の後、この確認をもう一度行うと"),
           tr("(key I on the desktop).", "結果が分かります (デスクトップで I)")]
    end
    i = 0
    while i < a.length
      @gfx.draw_text(x, y + i * 16, a[i], theme_fg)
      i += 1
    end
  end

  # A mouse seen from above: the buttons light up while they are held, and the
  # dot in the lower half goes where the places found say.
  def draw_mouse(x, y, w, h)
    r = w * 2 / 5
    bh = h * 2 / 5
    mid = x + w / 2
    raw = @mouse[:raw]
    ask = @mode == :ask && !@let_go && !@wait_still ? STEPS[@step] : nil
    @gfx.draw_round_rect(x, y, w, h, r, theme_fg)
    side(x + 11, y + 14, w / 2 - 18, bh - 18, ask == :left, @detect.down?(raw, @detect.left))
    side(mid + 8, y + 14, w / 2 - 18, bh - 18, ask == :right, @detect.down?(raw, @detect.right))
    @gfx.draw_line(x, y + bh, x + w - 1, y + bh, theme_fg)
    lit = ask == :middle || ask == :wheel
    down = @detect.down?(raw, @detect.middle) || turning?(raw)
    c = lit ? COL_ASK : (down ? COL_OK : theme_bg)
    @gfx.fill_round_rect(mid - 4, y + 10, 9, bh - 18, 3, c)
    @gfx.draw_round_rect(mid - 4, y + 10, 9, bh - 18, 3, theme_fg)
    cx = mid
    cy = y + bh + (h - bh) / 2
    if ask == :wheel
      @gfx.fill_triangle(mid - 7, y - 2, mid + 7, y - 2, mid, y - 11, COL_ASK)
    elsif ask == :h
      arrows(cx, cy, true)
    elsif ask == :v
      arrows(cx, cy, false)
    elsif @detect.x
      @gfx.fill_circle(cx + @dot_x * (w / 2 - 8) / 100, cy + @dot_y * ((h - bh) / 2 - 12) / 100, 3, theme_accent)
    end
  end

  def turning?(raw)
    b = @detect.wheel
    b && @detect.mine?(raw) && (raw[b / 8] || 0) != 0
  end

  def side(x, y, w, h, ask, down)
    if ask || down
      @gfx.fill_round_rect(x, y, w, h, 6, ask ? COL_ASK : COL_OK)
    else
      @gfx.draw_round_rect(x, y, w, h, 6, theme_border)
    end
  end

  def arrows(cx, cy, across)
    if across
      @gfx.fill_triangle(cx - 10, cy - 8, cx - 10, cy + 8, cx - 24, cy, COL_ASK)
      @gfx.fill_triangle(cx + 10, cy - 8, cx + 10, cy + 8, cx + 24, cy, COL_ASK)
    else
      @gfx.fill_triangle(cx - 8, cy - 8, cx + 8, cy - 8, cx, cy - 22, COL_ASK)
      @gfx.fill_triangle(cx - 8, cy + 8, cx + 8, cy + 8, cx, cy + 22, COL_ASK)
    end
  end

  def trace(r)
    return if @detect.x.nil? || !@detect.mine?(r)
    @dot_x = within(@dot_x + @detect.value(r, @detect.x[0], @detect.x[1]))
    @dot_y = within(@dot_y + @detect.value(r, @detect.y[0], @detect.y[1]))
  end

  def within(v)
    v > 100 ? 100 : (v < -100 ? -100 : v)
  end

  def draw_keys(x, y)
    b = ""
    case @mode
    when :ask
      a = ""
      a << tr("Space: no such button, or no answer   ", "Space = ない・反応しない   ") if @step >= 3
      a << tr("BackSpace: back   ", "BackSpace = 1 つ戻る   ") if @step >= 1
      a << tr("Esc: quit", "Esc = 終わる")
    when :done
      a = tr("Enter: check again   BackSpace: back   Esc: quit", "Enter = 最初から   BackSpace = 1 つ戻る   Esc = 終わる")
      b << tr("S: save   ", "S = 登録する   ") if can_save?
      b << tr("W: use the wheel   ", "W = ホイールを使えるようにする   ") if can_ask_native?
      b << tr("D: remove this app's entry", "D = このアプリの登録を消す") if @entry && @entry[2]
    when :native
      a = tr("Enter: yes   Esc: no", "Enter = はい   Esc = いいえ")
    else
      a = tr("R: reboot now   Esc: quit", "R = 今すぐ再起動   Esc = 終わる")
    end
    @gfx.draw_text(x, y, a, theme_fg)
    @gfx.draw_text(x, y + 14, b, theme_fg) if b != ""
  end
end
