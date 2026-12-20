# frozen_string_literal: true

# Local stand-in for the Smalruby Mesh v2 server (AWS AppSync + DynamoDB),
# for trying a Family mruby machine as a mesh node without touching the real
# service. It speaks the same GraphQL over HTTP POST (polling only; there is
# no realtime WebSocket, and createGroup / joinGroup answer
# useWebSocket: false so every client polls pollGroupData).
#
# Everything is kept in memory. Behaviour follows the resolvers in
# smalruby3-editor infra/smalruby-mesh-v2 (see doc/smalruby_bridge/report/m0.md
# for what differs).
#
#   ruby tools/smalruby_mesh/mesh_server.rb [--port 18490] [--bind 127.0.0.1]
#        [--api-key local-dev-key] [--poll-seconds 2] [--max-conn-seconds 1500]
#        [--log FILE]

require "webrick"
require "json"
require "zlib"
require "securerandom"
require "time"
require "optparse"
require_relative "mini_graphql"

module SmalrubyMesh
  class MeshError < StandardError
    attr_reader :error_type

    def initialize(message, error_type)
      super(message)
      @error_type = error_type
    end
  end

  # Field types for shaping answers (only object-valued fields are listed).
  TYPES = {
    "Query" => {
      "listGroupsByDomain" => "Group", "searchGroupsByNamePrefix" => "Group",
      "getNodeStatus" => "NodeStatus", "listGroupStatuses" => "NodeStatus",
      "listNodesInGroup" => "Node", "getEventsSince" => "Event",
      "pollGroupData" => "PollGroupData"
    },
    "Mutation" => {
      "createGroup" => "Group", "joinGroup" => "Node",
      "leaveGroup" => "LeaveGroupPayload", "dissolveGroup" => "MeshMessage",
      "renewHeartbeat" => "HeartbeatPayload",
      "sendMemberHeartbeat" => "MemberHeartbeatPayload",
      "reportDataByNode" => "MeshMessage", "fireEventsByNode" => "MeshMessage",
      "recordEventsByNode" => "RecordEventsPayload"
    },
    "MeshMessage" => {
      "nodeStatus" => "NodeStatus", "batchEvent" => "BatchEvent",
      "groupDissolve" => "GroupDissolvePayload"
    },
    "NodeStatus" => { "data" => "SensorData" },
    "BatchEvent" => { "events" => "Event" },
    "PollGroupData" => { "events" => "Event", "nodeStatuses" => "NodeStatus" }
  }.freeze

  ID_RE = /\A[A-Za-z0-9_\-]{1,128}\z/
  VALUE_MAX = 1000

  # In-memory mesh state. All public methods take and return plain Hashes
  # with String keys, shaped like the GraphQL types.
  class Store
    def initialize(opts)
      @opts = opts
      @lock = Mutex.new
      @groups = {}   # "id@domain" => group hash (+ "heartbeatAt")
      @nodes = {}    # "id@domain" => { nodeId => { "expires" => Time } }
      @statuses = {} # "id@domain" => { nodeId => status hash }
      @events = {}   # "id@domain" => [event hash with "cursor"], sorted
      @secret = opts[:secret]
    end

    def now = Time.now.utc
    def iso(t) = t.iso8601(3)

    def call(field, args, source_ip)
      @lock.synchronize do
        purge
        send("f_#{field}", args, source_ip)
      end
    rescue NoMethodError => e
      raise unless e.name.to_s == "f_#{field}"
      raise MeshError.new("Unknown field #{field}", "UnknownField")
    end

    private

    def key(group_id, domain) = "#{group_id}@#{domain}"

    # Same as CreateDomainUseCase: CRC32 of secret + source IP, in hex.
    def f_createDomain(_args, source_ip)
      Zlib.crc32(@secret + (source_ip || "none")).to_s(16)
    end

    def f_createGroup(a, _ip)
      check_id!(a["hostId"], "hostId")
      name = a["name"].to_s
      raise MeshError.new("name must be 1-1024 characters", "ValidationError") if name.empty? || name.size > 1024
      existing = @groups.values.find { |g| g["hostId"] == a["hostId"] && g["domain"] == a["domain"] }
      return public_group(existing) if existing

      max = @opts[:max_conn_seconds]
      if a["maxConnectionTimeSeconds"].is_a?(Integer) && a["maxConnectionTimeSeconds"].between?(1, max)
        max = a["maxConnectionTimeSeconds"]
      end
      id = SecureRandom.uuid
      g = {
        "id" => id, "domain" => a["domain"], "fullId" => "#{id}@#{a['domain']}",
        "name" => name, "hostId" => a["hostId"], "expiresAt" => iso(now + max),
        "heartbeatIntervalSeconds" => @opts[:host_hb_interval],
        "useWebSocket" => false, "pollingIntervalSeconds" => @opts[:poll_seconds],
        "heartbeatAt" => now
      }
      k = key(id, a["domain"])
      @groups[k] = g
      @nodes[k] = {}
      @statuses[k] = {}
      @events[k] = []
      log("createGroup #{name} host=#{a['hostId']} -> #{id}")
      public_group(g)
    end

    def f_joinGroup(a, _ip)
      g = group!(a)
      check_id!(a["nodeId"], "nodeId")
      @nodes[key(g["id"], g["domain"])][a["nodeId"]] = { "expires" => now + @opts[:member_hb_ttl] }
      log("joinGroup #{a['nodeId']} -> #{g['id']}")
      {
        "id" => a["nodeId"], "name" => a["nodeId"], "groupId" => g["id"], "domain" => g["domain"],
        "expiresAt" => g["expiresAt"], "heartbeatIntervalSeconds" => @opts[:member_hb_interval],
        "useWebSocket" => false, "pollingIntervalSeconds" => @opts[:poll_seconds]
      }
    end

    def f_leaveGroup(a, _ip)
      k = key(a["groupId"], a["domain"])
      @nodes[k]&.delete(a["nodeId"])
      @statuses[k]&.delete(a["nodeId"])
      log("leaveGroup #{a['nodeId']}")
      { "peerId" => a["nodeId"], "groupId" => a["groupId"], "domain" => a["domain"],
        "message" => "Successfully left group" }
    end

    def f_dissolveGroup(a, _ip)
      g = group!(a)
      raise MeshError.new("Only the host can dissolve the group", "Unauthorized") unless g["hostId"] == a["hostId"]
      drop_group(key(g["id"], g["domain"]))
      log("dissolveGroup #{g['id']}")
      msg = { "groupId" => g["id"], "domain" => g["domain"], "message" => "Group dissolved by host" }
      { "groupId" => g["id"], "domain" => g["domain"], "nodeStatus" => nil, "batchEvent" => nil,
        "groupDissolve" => msg }
    end

    def f_renewHeartbeat(a, _ip)
      g = group!(a)
      raise MeshError.new("Only the host can renew the heartbeat", "Unauthorized") unless g["hostId"] == a["hostId"]
      g["heartbeatAt"] = now
      { "groupId" => g["id"], "domain" => g["domain"], "expiresAt" => g["expiresAt"],
        "heartbeatIntervalSeconds" => @opts[:host_hb_interval] }
    end

    def f_sendMemberHeartbeat(a, _ip)
      g = group!(a)
      nodes = @nodes[key(g["id"], g["domain"])]
      raise MeshError.new("Node not found: #{a['nodeId']}", "NodeNotFound") unless nodes.key?(a["nodeId"])
      exp = now + @opts[:member_hb_ttl]
      nodes[a["nodeId"]]["expires"] = exp
      { "nodeId" => a["nodeId"], "groupId" => g["id"], "domain" => g["domain"],
        "expiresAt" => iso(exp), "heartbeatIntervalSeconds" => @opts[:member_hb_interval] }
    end

    def f_reportDataByNode(a, _ip)
      g = group!(a)
      check_id!(a["nodeId"], "nodeId")
      data = Array(a["data"]).map { |d| { "key" => d["key"].to_s, "value" => d["value"].to_s } }
      st = { "nodeId" => a["nodeId"], "groupId" => g["id"], "domain" => g["domain"],
             "data" => data, "timestamp" => iso(now) }
      # Like the PutItem in the real resolver: the new list replaces the old one.
      @statuses[key(g["id"], g["domain"])][a["nodeId"]] = st
      log("reportData #{a['nodeId']} #{data.map { |d| "#{d['key']}=#{d['value']}" }.join(' ')}")
      { "groupId" => g["id"], "domain" => g["domain"], "nodeStatus" => st, "batchEvent" => nil,
        "groupDissolve" => nil }
    end

    # The real resolver only publishes these to subscribers (a None data
    # source) and does not store them; here they are stored, since every
    # client polls.
    def f_fireEventsByNode(a, _ip)
      evs = store_events(a)
      g = group!(a)
      batch = { "events" => evs, "firedByNodeId" => a["nodeId"], "groupId" => g["id"],
                "domain" => g["domain"], "timestamp" => evs.last ? evs.last["timestamp"] : iso(now) }
      { "groupId" => g["id"], "domain" => g["domain"], "nodeStatus" => nil, "batchEvent" => batch,
        "groupDissolve" => nil }
    end

    def f_recordEventsByNode(a, _ip)
      evs = store_events(a)
      { "groupId" => a["groupId"], "domain" => a["domain"], "recordedCount" => evs.size,
        "nextSince" => evs.last ? evs.last["cursor"] : "EVENT##{iso(now)}" }
    end

    def f_getEventsSince(a, _ip)
      events_since(a)
    end

    def f_pollGroupData(a, _ip)
      { "events" => events_since(a), "nodeStatuses" => statuses(a) }
    end

    def f_listGroupStatuses(a, _ip) = statuses(a)

    def f_getNodeStatus(a, _ip)
      @statuses.each_value { |h| return h[a["nodeId"]] if h.key?(a["nodeId"]) }
      nil
    end

    def f_listGroupsByDomain(a, _ip)
      @groups.values.select { |g| g["domain"] == a["domain"] }.map { |g| public_group(g) }
    end

    def f_searchGroupsByNamePrefix(a, _ip)
      prefix = a["namePrefix"].to_s
      limit = a["limit"].is_a?(Integer) ? a["limit"] : 10
      @groups.values.select { |g| !prefix.empty? && g["name"].start_with?(prefix) }
             .first(limit).map { |g| public_group(g) }
    end

    # Like the real one, the host is not in this list.
    def f_listNodesInGroup(a, _ip)
      g = @groups[key(a["groupId"], a["domain"])]
      return [] unless g
      @nodes[key(g["id"], g["domain"])].keys.map do |id|
        { "id" => id, "name" => id, "groupId" => g["id"], "domain" => g["domain"] }
      end
    end

    # --- helpers ---

    def store_events(a)
      g = group!(a)
      check_id!(a["nodeId"], "nodeId")
      list = @events[key(g["id"], g["domain"])]
      ts = iso(now)
      out = Array(a["events"]).map do |e|
        payload = e["payload"]
        raise MeshError.new("payload too long", "ValidationError") if payload && utf16_length(payload.to_s) > VALUE_MAX
        order = e["orderKey"].to_s
        cursor = order.empty? ? "EVENT##{ts}##{SecureRandom.uuid}" : "EVENT##{ts}##{order}##{SecureRandom.hex(4)}"
        { "name" => e["eventName"].to_s, "firedByNodeId" => a["nodeId"], "groupId" => g["id"],
          "domain" => g["domain"], "payload" => payload, "timestamp" => ts, "cursor" => cursor,
          "orderKey" => order.empty? ? nil : order, "storedAt" => now }
      end
      list.concat(out)
      list.sort_by! { |e| e["cursor"] }
      log("events #{a['nodeId']} #{out.map { |e| e['payload'] ? "#{e['name']}(#{e['payload']})" : e['name'] }.join(' ')}")
      out
    end

    def events_since(a)
      list = @events[key(a["groupId"], a["domain"])] || []
      since = a["since"].to_s
      sk = since.start_with?("EVENT#") ? since : "EVENT##{since}"
      list.select { |e| e["cursor"] > sk }.first(100)
    end

    def statuses(a)
      (@statuses[key(a["groupId"], a["domain"])] || {}).values
    end

    def group!(a)
      g = @groups[key(a["groupId"], a["domain"])]
      raise MeshError.new("Group not found: #{a['groupId']}@#{a['domain']}", "GroupNotFound") unless g
      g
    end

    def public_group(g) = g.reject { |k, _| k == "heartbeatAt" }

    def check_id!(id, name)
      raise MeshError.new("#{name} is invalid", "ValidationError") unless id.is_a?(String) && id.match?(ID_RE)
    end

    # The client counts characters in UTF-16 code units (an emoji is 2).
    def utf16_length(text)
      text.encode("UTF-16LE", invalid: :replace, undef: :replace).bytesize / 2
    end

    def drop_group(k)
      @groups.delete(k)
      @nodes.delete(k)
      @statuses.delete(k)
      @events.delete(k)
    end

    # Groups die when the host stops sending heartbeats or the connection
    # time runs out; members when theirs stop; events after a short TTL.
    def purge
      t = now
      @groups.each do |k, g|
        if Time.iso8601(g["expiresAt"]) < t || g["heartbeatAt"] + @opts[:host_hb_ttl] < t
          log("group #{g['id']} expired")
          drop_group(k)
        end
      end
      @nodes.each_value { |h| h.delete_if { |_, n| n["expires"] < t } }
      @events.each_value { |l| l.delete_if { |e| e["storedAt"] + @opts[:event_ttl] < t } }
    end

    def log(msg) = @opts[:logger].call(msg)
  end

  class Servlet < WEBrick::HTTPServlet::AbstractServlet
    def initialize(server, store, opts)
      super(server)
      @store = store
      @opts = opts
    end

    def cors(res)
      res["Access-Control-Allow-Origin"] = "*"
      res["Access-Control-Allow-Methods"] = "POST, OPTIONS"
      res["Access-Control-Allow-Headers"] = "content-type, x-api-key, x-amz-user-agent, x-amz-date, authorization"
      res["Access-Control-Max-Age"] = "600"
    end

    def do_OPTIONS(_req, res)
      cors(res)
      res.status = 204
    end

    def do_POST(req, res)
      cors(res)
      res["Content-Type"] = "application/json"
      unless req["x-api-key"] == @opts[:api_key]
        res.status = 401
        res.body = JSON.generate("errors" => [{ "errorType" => "UnauthorizedException",
                                                "message" => "You are not authorized to make this call." }])
        return
      end
      body = JSON.parse(req.body || "{}")
      res.body = JSON.generate(execute(body, req.peeraddr[3]))
    rescue JSON::ParserError, MiniGraphQL::ParseError => e
      res.status = 400
      res.body = JSON.generate("errors" => [{ "errorType" => "MalformedHttpRequestException", "message" => e.message }])
    end

    def execute(body, ip)
      op = MiniGraphQL::Parser.parse(body["query"].to_s)
      raise MiniGraphQL::ParseError, "subscriptions need the realtime endpoint, which this server lacks" if op.type == "subscription"
      vars = body["variables"] || {}
      root = op.type == "mutation" ? "Mutation" : "Query"
      data = {}
      errors = []
      op.selections.each do |f|
        if f.name == "__typename"
          data[f.key] = root
          next
        end
        begin
          value = @store.call(f.name, MiniGraphQL.resolve_args(f.args, vars), ip)
          data[f.key] = MiniGraphQL.shape(value, f.selections, TYPES.dig(root, f.name), TYPES)
        rescue MeshError => e
          data[f.key] = nil
          errors << { "path" => [f.key], "errorType" => e.error_type, "message" => e.message,
                      "locations" => [] }
        end
      end
      errors.empty? ? { "data" => data } : { "data" => data, "errors" => errors }
    end
  end

  def self.main(argv)
    opts = {
      port: 18_490, bind: "127.0.0.1", api_key: "local-dev-key", poll_seconds: 2,
      max_conn_seconds: 1500, host_hb_interval: 60, host_hb_ttl: 150,
      member_hb_interval: 120, member_hb_ttl: 600, event_ttl: 30,
      secret: "local-secret", log: nil
    }
    OptionParser.new do |o|
      o.on("--port N", Integer) { |v| opts[:port] = v }
      o.on("--bind ADDR") { |v| opts[:bind] = v }
      o.on("--api-key KEY") { |v| opts[:api_key] = v }
      o.on("--poll-seconds N", Integer) { |v| opts[:poll_seconds] = v }
      o.on("--max-conn-seconds N", Integer) { |v| opts[:max_conn_seconds] = v }
      o.on("--log FILE") { |v| opts[:log] = v }
    end.parse!(argv)

    out = opts[:log] ? File.open(opts[:log], "a") : $stdout
    out.sync = true
    opts[:logger] = ->(m) { out.puts("#{Time.now.strftime('%H:%M:%S.%L')} #{m}") }

    store = Store.new(opts)
    server = WEBrick::HTTPServer.new(BindAddress: opts[:bind], Port: opts[:port],
                                     Logger: WEBrick::Log.new(File::NULL), AccessLog: [])
    server.mount("/graphql", Servlet, store, opts)
    %w[INT TERM].each { |s| trap(s) { server.shutdown } }
    opts[:logger].call("mesh server on http://#{opts[:bind]}:#{opts[:port]}/graphql")
    server.start
  end
end

SmalrubyMesh.main(ARGV) if $PROGRAM_NAME == __FILE__
