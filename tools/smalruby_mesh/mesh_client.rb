# frozen_string_literal: true

# A Smalruby Mesh v2 member in plain Ruby (polling only), for the PC.
# The terminal app flash/app/test/smalruby_mesh.app.rb carries the same
# calls in a smaller form.
#
#   ruby tools/smalruby_mesh/mesh_client.rb [--url http://127.0.0.1:18490/graphql]
#        [--api-key local-dev-key] [--group NAME_PREFIX] [--report key=value ...]
#        [--send name[=value] ...] [--seconds N]
#
# It joins the newest group of its domain (or the newest whose name starts with
# --group), prints the messages and sensor values it sees, reports the values
# given with --report and sends the messages given with --send.

require "net/http"
require "json"
require "uri"
require "securerandom"
require "time"
require "optparse"

module SmalrubyMesh
  class Client
    attr_reader :node_id, :domain, :group_id, :group_name

    def initialize(url, api_key, node_id: SecureRandom.hex(16))
      @uri = URI.parse(url)
      @api_key = api_key
      @node_id = node_id
      @since = nil
      @seq = 0
    end

    def gql(query, variables = {})
      http = Net::HTTP.new(@uri.host, @uri.port)
      http.use_ssl = @uri.scheme == "https"
      res = http.post(@uri.request_uri, JSON.generate("query" => query, "variables" => variables),
                      "Content-Type" => "application/json", "x-api-key" => @api_key)
      body = JSON.parse(res.body)
      raise "#{body['errors'][0]['errorType']}: #{body['errors'][0]['message']}" if body["errors"]
      body["data"]
    end

    def create_domain
      @domain = gql("mutation { createDomain }")["createDomain"]
    end

    def list_groups
      gql("query($d: String!) { listGroupsByDomain(domain: $d) { id name hostId } }",
          "d" => @domain)["listGroupsByDomain"]
    end

    def join(group)
      @since = Time.now.utc.iso8601(3)
      node = gql(<<~GQL, "g" => group["id"], "d" => @domain, "n" => @node_id)["joinGroup"]
        mutation($g: ID!, $d: String!, $n: ID!) {
          joinGroup(groupId: $g, domain: $d, nodeId: $n, useWebSocket: false) {
            id domain pollingIntervalSeconds heartbeatIntervalSeconds
          }
        }
      GQL
      @group_id = group["id"]
      @group_name = group["name"]
      node
    end

    # Returns [events from others, statuses]. Each event is
    # {"name","payload","firedByNodeId"}; statuses are {nodeId => {key => value}}.
    def poll
      d = gql(<<~GQL, "g" => @group_id, "d" => @domain, "s" => @since)["pollGroupData"]
        query($g: ID!, $d: String!, $s: String!) {
          pollGroupData(groupId: $g, domain: $d, since: $s) {
            events { name firedByNodeId payload timestamp cursor }
            nodeStatuses { nodeId data { key value } }
          }
        }
      GQL
      events = d["events"]
      @since = events.last["cursor"] unless events.empty?
      statuses = d["nodeStatuses"].to_h { |s| [s["nodeId"], s["data"].to_h { |x| [x["key"], x["value"]] }] }
      [events.reject { |e| e["firedByNodeId"] == @node_id }, statuses]
    end

    def report(data)
      list = data.map { |k, v| { "key" => k.to_s, "value" => v.to_s } }
      gql(<<~GQL, "g" => @group_id, "d" => @domain, "n" => @node_id, "data" => list)
        mutation($g: ID!, $d: String!, $n: ID!, $data: [SensorDataInput!]!) {
          reportDataByNode(groupId: $g, domain: $d, nodeId: $n, data: $data) { groupId }
        }
      GQL
    end

    def send_events(list)
      evs = list.map do |name, payload|
        @seq += 1
        t = Time.now
        { "eventName" => name, "payload" => payload, "firedAt" => t.utc.iso8601(3),
          "orderKey" => "#{t.strftime('%Y%m%d%H%M%S')}-#{format('%07d', @seq)}" }
      end
      gql(<<~GQL, "g" => @group_id, "d" => @domain, "n" => @node_id, "e" => evs)
        mutation($g: ID!, $d: String!, $n: ID!, $e: [EventInput!]!) {
          recordEventsByNode(groupId: $g, domain: $d, nodeId: $n, events: $e) { recordedCount }
        }
      GQL
    end

    def heartbeat
      gql("mutation($g: ID!, $d: String!, $n: ID!) { sendMemberHeartbeat(groupId: $g, domain: $d, nodeId: $n) { expiresAt } }",
          "g" => @group_id, "d" => @domain, "n" => @node_id)
    end

    def leave
      gql("mutation($g: ID!, $d: String!, $n: ID!) { leaveGroup(groupId: $g, domain: $d, nodeId: $n) { message } }",
          "g" => @group_id, "d" => @domain, "n" => @node_id)
    end
  end

  def self.client_main(argv)
    url = "http://127.0.0.1:18490/graphql"
    key = "local-dev-key"
    prefix = nil
    reports = {}
    sends = []
    seconds = 30
    OptionParser.new do |o|
      o.on("--url URL") { |v| url = v }
      o.on("--api-key KEY") { |v| key = v }
      o.on("--group PREFIX") { |v| prefix = v }
      o.on("--report KV") { |v| k, val = v.split("=", 2); reports[k] = val.to_s }
      o.on("--send NV") { |v| n, val = v.split("=", 2); sends << [n, val] }
      o.on("--seconds N", Integer) { |v| seconds = v }
    end.parse!(argv)

    c = Client.new(url, key)
    c.create_domain
    group = nil
    until group
      groups = c.list_groups
      group = groups.reverse.find { |g| prefix.nil? || g["name"].start_with?(prefix) }
      unless group
        puts "no group in domain #{c.domain} yet; waiting"
        sleep 2
      end
    end
    c.join(group)
    puts "joined #{group['name']} (#{group['id']}) as #{c.node_id[0, 6]}"
    c.report(reports) unless reports.empty?
    c.send_events(sends) unless sends.empty?
    last = {}
    deadline = Time.now + seconds
    while Time.now < deadline
      events, statuses = c.poll
      events.each { |e| puts "#{Time.now.strftime('%H:%M:%S.%L')} message #{e['name']} value=#{e['payload'].inspect}" }
      statuses.each do |nid, data|
        next if nid == c.node_id || last[nid] == data
        last[nid] = data
        puts "#{Time.now.strftime('%H:%M:%S.%L')} values of #{nid[0, 6]}: #{data}"
      end
      sleep 2
    end
    c.leave
  end
end

SmalrubyMesh.client_main(ARGV) if $PROGRAM_NAME == __FILE__
