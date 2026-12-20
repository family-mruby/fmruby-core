# A Smalruby Mesh v2 member on the machine (trial, polling only).
#
# Joins the first mesh group of its domain on a local mesh server
# (tools/smalruby_mesh/mesh_server.rb), shows the messages Smalruby sends and
# the values it shares, and reports values of its own:
#   Space      send the message "button" with the press count as its value
#   Up / Down  change the value "temp" (read in Smalruby with "temp sensor value")
#   R          leave and look for a group again
# The server address is the first line of /home/smalruby_mesh.txt (the API
# key the second line); without the file it is the local default below.

class SmalrubyMeshApp < FmrbApp
  DEFAULT_URL = "http://127.0.0.1:18490/graphql"
  DEFAULT_KEY = "local-dev-key"
  POLL_MS = 2000
  HEARTBEAT_MS = 100_000

  def on_create
    @gfx.set_font(:ja, 12)
    read_config
    @node_id = make_node_id
    @state = "start"
    @messages = []
    @values = {}
    @temp = 20
    @presses = 0
    @since = nil
    @next_poll = 0
    @next_heartbeat = 0
    @error = ""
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

  # --- GraphQL over HTTP POST ---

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
    @state = "joined"
    @next_heartbeat = Machine.board_millis + HEARTBEAT_MS
    Log.info("smalruby_mesh: joined #{@group_id} as #{@node_id}")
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
        add_message(e["name"], e["payload"])
      end
    end
    d["nodeStatuses"].each do |st|
      next if st["nodeId"] == @node_id
      st["data"].each { |kv| @values[kv["key"]] = kv["value"] }
    end
  end

  def add_message(name, payload)
    line = payload ? "#{name}: #{payload}" : name
    Log.info("smalruby_mesh: got #{line}")
    @messages << line
    @messages.shift while @messages.size > 4
  end

  # The server keeps only the last list a node reported, so send every key.
  def report_values
    data = [{ "key" => "temp", "value" => @temp.to_s }, { "key" => "presses", "value" => @presses.to_s }]
    gql("mutation($g: ID!, $d: String!, $n: ID!, $v: [SensorDataInput!]!) { reportDataByNode(groupId: $g, domain: $d, nodeId: $n, data: $v) { groupId } }",
        { "g" => @group_id, "d" => @domain, "n" => @node_id, "v" => data })
  end

  def send_message(name, payload)
    ev = [{ "eventName" => name, "payload" => payload, "firedAt" => iso_now }]
    gql("mutation($g: ID!, $d: String!, $n: ID!, $e: [EventInput!]!) { recordEventsByNode(groupId: $g, domain: $d, nodeId: $n, events: $e) { recordedCount } }",
        { "g" => @group_id, "d" => @domain, "n" => @node_id, "e" => ev })
    Log.info("smalruby_mesh: sent #{name}: #{payload}")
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
    Log.info("smalruby_mesh: #{@error}")
    if @error.index("GroupNotFound") || @error.index("NodeNotFound")
      @group_id = nil
      @state = "group closed"
      @values = {}
    end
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
    return unless ev[:type] == :key_down
    case ev[:scancode]
    when FmrbConst::KEY_SPACE
      return unless @group_id
      @presses += 1
      guarded do
        send_message("button", @presses.to_s)
        report_values
      end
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
      @values = {}
    else
      return
    end
    draw_screen
  end

  def draw_screen
    clear_user_area
    fg = theme_fg
    dim = theme_border
    y = 4
    if @group_id
      @gfx.draw_text(4, y, "Mesh: #{@group_name.to_s[0, 6]}  [#{@node_id[0, 6]}]", theme_accent)
    else
      @gfx.draw_text(4, y, "Mesh: #{@state}", theme_accent)
    end
    y += 16
    @gfx.draw_text(4, y, "temp=#{@temp}  presses=#{@presses}", fg)
    y += 16
    @gfx.draw_text(4, y, "Smalruby values:", dim)
    y += 14
    line = String.new
    @values.each { |k, v| line << "#{k}=#{v} " }
    @gfx.draw_text(4, y, line.empty? ? "-" : line[0, 36], fg)
    y += 16
    @gfx.draw_text(4, y, "Messages:", dim)
    y += 14
    @messages.each do |m|
      @gfx.draw_text(4, y, m[0, 36], fg)
      y += 14
    end
    @gfx.draw_text(4, @user_area_height - 14, @error[0, 36], dim) unless @error.empty?
    present_window
  end

  def on_destroy
    leave
  end
end
