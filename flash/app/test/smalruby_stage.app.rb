# A cat on the machine that Smalruby blocks move (trial, polling only).
#
# Joins the newest mesh group of its domain on a local mesh server
# (tools/smalruby_mesh/mesh_server.rb) as smalruby_mesh.app.rb does, and acts
# on what the Smalruby project sends:
#
#   message "move"  value: steps (default 10)   walk the way it faces
#   message "turn"  value: degrees (default 15) turn right (minus: left)
#   message "say"   value: text                 speech bubble (empty: none)
#   message "color" value: red / 1 / aka ...    change its colour
#   message "note"  value: 60 / do / re ...     play a note (60 is middle C)
#   variable "x", "y"                           where it stands (Scratch's
#                                                stage: x -240..240, y -180..180)
#
# and sends back:
#   Space or a click on the character   message "button" (value "space" or
#                                        "click")
#   Up / Down                           variable "temp" (Smalruby reads it with
#                                        "temp sensor value")
#   R                                   leave and look for a group again
#
# The server address is the first line of /home/smalruby_mesh.txt (the API
# key the second line); without the file it is the local default below.

class SmalrubyStageApp < FmrbApp
  DEFAULT_URL = "http://127.0.0.1:18490/graphql"
  DEFAULT_KEY = "local-dev-key"
  POLL_MS = 2000
  HEARTBEAT_MS = 100_000
  NOTE_MS = 400
  STATUS_H = 14
  BODY_R = 16

  def on_create
    @gfx.set_font(:ja, 12)
    read_config
    @node_id = make_node_id
    @state = "start"
    @group_id = nil
    @since = nil
    @next_poll = 0
    @next_heartbeat = 0
    @error = ""
    @temp = 20
    @seen = {}
    # The character, in Scratch's stage units.
    @cx = 0.0
    @cy = 0.0
    @dir = 90
    @say = ""
    @color_names = [
      ["red", "aka", "あか", "赤"], ["orange", "daidai", "だいだい", "オレンジ"],
      ["yellow", "kiiro", "きいろ", "黄色"], ["green", "midori", "みどり", "緑"],
      ["blue", "ao", "あお", "青"], ["purple", "murasaki", "むらさき", "紫"],
      ["pink", "momo", "ピンク", "もも"], ["black", "kuro", "くろ", "黒"]
    ]
    @color_values = [0xE0, 0xF0, 0xFC, 0x1C, 0x03, 0x63, 0xEE, 0x00]
    @color_index = 1
    @note_names = [
      ["do", "ド", "ど"], ["re", "レ", "れ"], ["mi", "ミ", "み"], ["fa", "ファ", "ふぁ"],
      ["so", "ソ", "そ"], ["la", "ラ", "ら"], ["si", "シ", "し"]
    ]
    @note_steps = [0, 2, 4, 5, 7, 9, 11]
    @audio = FmrbAudio.new(self)
    @note_shown = nil
    @note_timer = nil
    draw_screen
  end

  def read_config
    @url = DEFAULT_URL
    @key = DEFAULT_KEY
    begin
      lines = File.read("/home/smalruby_mesh.txt").split("\n")
      @url = lines[0].strip if lines[0] && !lines[0].strip.empty?
      @key = lines[1].strip if lines[1] && !lines[1].strip.empty?
    rescue
      # no file: keep the defaults
    end
    uri = ::URI.parse(@url)
    @host = uri.host
    @port = uri.port
    @path = uri.path
  end

  def make_node_id
    id = String.new
    i = 0
    while i < 32
      id << "0123456789abcdef"[rand(16)]
      i += 1
    end
    id
  end

  # --- mesh (GraphQL over HTTP POST), as in smalruby_mesh.app.rb ---

  def gql(query, vars)
    http = ::Net::HTTP.new(@host, @port)
    body = ::JSON.generate({ "query" => query, "variables" => vars })
    res = http.post(@path, body, { "Content-Type" => "application/json", "x-api-key" => @key })
    http.finish
    data = ::JSON.parse(res.body)
    if data["errors"]
      e = data["errors"][0]
      raise "#{e['errorType']}: #{e['message']}"
    end
    data["data"]
  end

  def iso_now
    t = Time.now
    format("%04d-%02d-%02dT%02d:%02d:%02d.000Z", t.year, t.month, t.day, t.hour, t.min, t.sec)
  end

  def connect
    @domain = gql("mutation { createDomain }", {})["createDomain"]
    groups = gql("query($d: String!) { listGroupsByDomain(domain: $d) { id name } }",
                 { "d" => @domain })["listGroupsByDomain"]
    if groups.empty?
      @state = "waiting for a host"
      return
    end
    g = groups[groups.size - 1]
    gql("mutation($g: ID!, $d: String!, $n: ID!) { joinGroup(groupId: $g, domain: $d, nodeId: $n, useWebSocket: false) { id } }",
        { "g" => g["id"], "d" => @domain, "n" => @node_id })
    @group_id = g["id"]
    @group_name = g["name"]
    @since = nil
    @seen = {}
    @state = "joined"
    @next_heartbeat = Machine.board_millis + HEARTBEAT_MS
    Log.info("smalruby_stage: joined #{@group_id} as #{@node_id}")
    report_values
  end

  def poll
    since = @since || "EVENT#"
    d = gql("query($g: ID!, $d: String!, $s: String!) { pollGroupData(groupId: $g, domain: $d, since: $s) { events { name firedByNodeId payload cursor } nodeStatuses { nodeId data { key value } } } }",
            { "g" => @group_id, "d" => @domain, "s" => since })["pollGroupData"]
    events = d["events"]
    first = @since.nil?
    @since = events.size > 0 ? events[events.size - 1]["cursor"] : (@since || "EVENT#")
    # The first answer is the backlog from before we joined: skip it.
    unless first
      events.each do |e|
        next if e["firedByNodeId"] == @node_id
        on_message(e["name"].to_s, e["payload"].to_s)
      end
    end
    d["nodeStatuses"].each do |st|
      next if st["nodeId"] == @node_id
      st["data"].each { |kv| on_variable(kv["key"].to_s, kv["value"].to_s) }
    end
  end

  # The server keeps only the last list a node reported, so send every key.
  def report_values
    data = [{ "key" => "temp", "value" => @temp.to_s }]
    gql("mutation($g: ID!, $d: String!, $n: ID!, $v: [SensorDataInput!]!) { reportDataByNode(groupId: $g, domain: $d, nodeId: $n, data: $v) { groupId } }",
        { "g" => @group_id, "d" => @domain, "n" => @node_id, "v" => data })
  end

  def send_message(name, payload)
    ev = [{ "eventName" => name, "payload" => payload, "firedAt" => iso_now }]
    gql("mutation($g: ID!, $d: String!, $n: ID!, $e: [EventInput!]!) { recordEventsByNode(groupId: $g, domain: $d, nodeId: $n, events: $e) { recordedCount } }",
        { "g" => @group_id, "d" => @domain, "n" => @node_id, "e" => ev })
    Log.info("smalruby_stage: sent #{name}: #{payload}")
  end

  def heartbeat
    gql("mutation($g: ID!, $d: String!, $n: ID!) { sendMemberHeartbeat(groupId: $g, domain: $d, nodeId: $n) { expiresAt } }",
        { "g" => @group_id, "d" => @domain, "n" => @node_id })
  end

  def leave
    return unless @group_id
    gql("mutation($g: ID!, $d: String!, $n: ID!) { leaveGroup(groupId: $g, domain: $d, nodeId: $n) { message } }",
        { "g" => @group_id, "d" => @domain, "n" => @node_id })
  rescue
    # the group may be gone already
  end

  # Any failure drops back to looking for a group (a dissolved or expired
  # group answers GroupNotFound).
  def guarded
    yield
    @error = ""
  rescue => e
    @error = e.message.to_s
    Log.info("smalruby_stage: #{@error}")
    if @error.index("GroupNotFound") || @error.index("NodeNotFound")
      @group_id = nil
      @state = "group closed"
    end
  end

  # --- what the messages and variables do ---

  def on_message(name, value)
    Log.info("smalruby_stage: got #{name}: #{value}")
    case name
    when "move" then walk(number_or(value, 10))
    when "turn" then @dir = (@dir + number_or(value, 15).to_i) % 360
    when "say" then @say = value
    when "color" then pick_color(value)
    when "note" then play_note(value)
    end
  end

  # A variable acts only when its value changes, so a "move" in between is
  # not undone by the same x coming round again.
  def on_variable(key, value)
    return unless key == "x" || key == "y"
    return if @seen[key] == value
    @seen[key] = value
    return if value.strip.empty?
    if key == "x"
      @cx = clamp(value.to_f, 240.0)
    else
      @cy = clamp(value.to_f, 180.0)
    end
  end

  def number_or(value, default)
    v = value.strip
    return default.to_f if v.empty?
    f = v.to_f
    (f == 0.0 && v != "0" && v != "0.0") ? default.to_f : f
  end

  def clamp(v, lim)
    return lim if v > lim
    return -lim if v < -lim
    v
  end

  def walk(steps)
    rad = @dir * ::Math::PI / 180.0
    @cx = clamp(@cx + steps * ::Math.sin(rad), 240.0)
    @cy = clamp(@cy + steps * ::Math.cos(rad), 180.0)
  end

  def pick_color(value)
    v = value.strip.downcase
    n = v.to_i
    if n >= 1 && n <= @color_values.size
      @color_index = n - 1
      return
    end
    i = 0
    while i < @color_names.size
      if @color_names[i].index(v)
        @color_index = i
        return
      end
      i += 1
    end
    @color_index = (@color_index + 1) % @color_values.size
  end

  def note_number(value)
    v = value.strip.downcase
    return 60 if v.empty?
    i = 0
    while i < @note_names.size
      return 60 + @note_steps[i] if @note_names[i].index(v)
      i += 1
    end
    n = v.to_i
    n = 60 if n <= 0
    n = 24 if n < 24
    n = 108 if n > 108
    n
  end

  def play_note(value)
    n = note_number(value)
    freq = (440.0 * (2.0**((n - 69) / 12.0))).to_i
    Log.info("smalruby_stage: note #{n} (#{freq} Hz)")
    @audio.note_on(FmrbAudio::CH_PULSE1, freq, 10, 2, 0)
    @note_shown = n
    clear_timer(@note_timer) if @note_timer
    @note_timer = set_timer(NOTE_MS) { end_note }
  end

  def end_note
    @note_timer = nil
    @audio.note_off(FmrbAudio::CH_PULSE1)
    @note_shown = nil
    draw_screen
  end

  # --- app ---

  def on_update
    now = Machine.board_millis
    if now >= @next_poll
      @next_poll = now + POLL_MS
      if @group_id
        guarded { poll }
      else
        guarded { connect }
      end
      draw_screen
    end
    if @group_id && now >= @next_heartbeat
      @next_heartbeat = now + HEARTBEAT_MS
      guarded { heartbeat }
    end
    100
  end

  def on_event(ev)
    case ev[:type]
    when :key_down
      case ev[:scancode]
      when FmrbConst::KEY_SPACE
        press("space")
      when FmrbConst::KEY_UP
        @temp += 1
        guarded { report_values } if @group_id
      when FmrbConst::KEY_DOWN
        @temp -= 1
        guarded { report_values } if @group_id
      when FmrbConst::KEY_R
        leave
        @group_id = nil
        @state = "start"
      else
        return
      end
      draw_screen
    when :mouse_down
      px, py = screen_pos
      dx = ev[:x] - px
      dy = ev[:y] - py
      r = BODY_R + 4
      press("click") if dx * dx + dy * dy <= r * r
    end
  end

  def press(what)
    return unless @group_id
    guarded { send_message("button", what) }
    @flash_until = Machine.board_millis + 600
  end

  def stage_h
    @user_area_height - STATUS_H
  end

  def scale
    sx = @user_area_width / 480.0
    sy = stage_h / 360.0
    sx < sy ? sx : sy
  end

  def screen_pos
    s = scale
    [(@user_area_width / 2 + @cx * s).to_i, (stage_h / 2 - @cy * s).to_i]
  end

  def draw_screen
    clear_user_area
    fg = theme_fg
    dim = theme_border
    w = @user_area_width
    h = stage_h
    @gfx.draw_rect(0, 0, w, h, dim)
    px, py = screen_pos
    draw_character(px, py)
    draw_bubble(px, py) unless @say.empty?
    @gfx.draw_text(px + BODY_R + 2, py - BODY_R - 4, "#{@note_shown}", theme_accent) if @note_shown
    status = if @group_id
               "Mesh #{@group_name.to_s[0, 6]}  temp=#{@temp}"
             else
               "Mesh: #{@state}  temp=#{@temp}"
             end
    status = @error unless @error.empty?
    @gfx.draw_text(2, h + 1, @gfx.fit_text(status, w - 4, ".."), @error.empty? ? fg : dim)
    present_window
  end

  # A cat face that stays upright (so it reads as a cat); its eyes look the
  # way it faces and a small arrow outside the head points there too.
  def draw_character(px, py)
    body = @color_values[@color_index]
    ln = body == 0x00 ? 0xFF : 0x00
    r = BODY_R
    # Ears first, so the head covers their bases.
    @gfx.fill_triangle(px - r, py - r - 5, px - r + 2, py - 4, px - 5, py - r + 1, body)
    @gfx.draw_triangle(px - r, py - r - 5, px - r + 2, py - 4, px - 5, py - r + 1, 0x00)
    @gfx.fill_triangle(px + r, py - r - 5, px + r - 2, py - 4, px + 5, py - r + 1, body)
    @gfx.draw_triangle(px + r, py - r - 5, px + r - 2, py - 4, px + 5, py - r + 1, 0x00)
    @gfx.fill_circle(px, py, r, body)
    @gfx.draw_circle(px, py, r, 0x00)
    rad = @dir * ::Math::PI / 180.0
    sx = ::Math.sin(rad)
    cy = -::Math.cos(rad)
    # Eyes, the pupils turned the way it faces.
    @gfx.fill_circle(px - 6, py - 4, 4, 0xFF)
    @gfx.fill_circle(px + 6, py - 4, 4, 0xFF)
    ox = (2 * sx).round
    oy = (2 * cy).round
    @gfx.fill_circle(px - 6 + ox, py - 4 + oy, 2, 0x00)
    @gfx.fill_circle(px + 6 + ox, py - 4 + oy, 2, 0x00)
    # Nose, mouth and whiskers.
    nose = body == 0xEE ? 0xE0 : 0xEE
    @gfx.fill_triangle(px - 2, py + 2, px + 2, py + 2, px, py + 4, nose)
    @gfx.draw_line(px, py + 4, px, py + 6, ln)
    @gfx.draw_line(px, py + 6, px - 2, py + 8, ln)
    @gfx.draw_line(px - 2, py + 8, px - 4, py + 6, ln)
    @gfx.draw_line(px, py + 6, px + 2, py + 8, ln)
    @gfx.draw_line(px + 2, py + 8, px + 4, py + 6, ln)
    @gfx.draw_line(px - 5, py + 3, px - r - 5, py + 1, ln)
    @gfx.draw_line(px - 5, py + 5, px - r - 5, py + 7, ln)
    @gfx.draw_line(px + 5, py + 3, px + r + 5, py + 1, ln)
    @gfx.draw_line(px + 5, py + 5, px + r + 5, py + 7, ln)
    # The heading arrow just outside the head.
    tx = (px + (r + 11) * sx).to_i
    ty = (py + (r + 11) * cy).to_i
    bx = px + (r + 4) * sx
    by = py + (r + 4) * cy
    @gfx.fill_triangle(tx, ty, (bx - 4 * cy).to_i, (by + 4 * sx).to_i,
                       (bx + 4 * cy).to_i, (by - 4 * sx).to_i, theme_accent)
  end

  def draw_bubble(px, py)
    # wrap_text gives at most two lines (the second ends in a mark if cut).
    lines = @gfx.wrap_text(@say, 156)
    bw = 8
    lines.each do |l|
      lw = @gfx.text_width(l) + 8
      bw = lw if lw > bw
    end
    bh = lines.size * 13 + 6
    bx = px + 8
    bx = @user_area_width - bw - 2 if bx + bw > @user_area_width - 2
    bx = 2 if bx < 2
    by = py - BODY_R - bh - 8
    by = py + BODY_R + 8 if by < 2
    @gfx.fill_round_rect(bx, by, bw, bh, 4, 0xFF)
    @gfx.draw_round_rect(bx, by, bw, bh, 4, theme_fg)
    ty = by < py ? by + bh : by
    @gfx.draw_line(px + 4, by < py ? py - BODY_R : py + BODY_R, bx + 6, ty, theme_fg)
    y = by + 3
    lines.each do |l|
      @gfx.draw_text(bx + 4, y, l, theme_fg)
      y += 13
    end
  end

  def on_destroy
    @audio.note_off(FmrbAudio::CH_PULSE1) if @audio
    leave
  end
end
