#!/usr/bin/env ruby
# frozen_string_literal: true
#
# Ask a Web app (doc/rack_server) on the machine and the same folder under
# CRuby's rackup (the real rack) the requests of cases.json, and say where
# the answers differ: the status, the headers of "compare" and the body
# (sha256 and length; for a "nobody" case only that it holds "contains").
#
#   ruby test/rack_server/compare.rb --stage            # copy fmruby-web's examples to flash/app/test/rack_server
#   ruby test/rack_server/compare.rb --app todo --device http://127.0.0.1:18080
#   ruby test/rack_server/compare.rb --unstage          # remove the copies
#   ruby test/rack_server/compare.rb --app wiki --web http://localhost:8006/wasm/web/webapp/8080/ --cdp 9222
#
# --app: the app of cases.json; it must be running on the machine (launch
# /app/web/NAME/NAME.app.toml, or /app/test/rack_server/NAME/NAME.app.toml
# for a staged one) and listening at --device. The tool starts rackup
# (-E none, WEBrick, rack required first) in the folder itself, on a free port, and stops it.
# The files an app writes (reset) are removed before each side runs.
# --cruby-only: rackup only (to check the samples run there).
# --web URL --cdp PORT: the browser build (N11b) instead of --device: the
# app runs in a Family mruby page of the browser whose remote debugging
# port is PORT, and the requests are asked from a tab at URL (the app's
# webapp/<port>/ address) through the page's Service Worker
# (web_ask.mjs). Its locations are put without the app's mount path.
# Prints one line per case and the time each side took; exits 1 on a
# difference.

require "json"
require "net/http"
require "digest"
require "fileutils"
require "optparse"
require "socket"

CORE = File.expand_path("../..", __dir__)
WEB = ENV["FMRB_WEB_DIR"] || File.expand_path("../fmruby-web", CORE)
STAGE = File.join(CORE, "flash/app/test/rack_server")
DATA = JSON.parse(File.read(File.join(__dir__, "cases.json")))

opts = { device: nil, app: nil, cruby_only: false, web: nil, cdp: nil }
OptionParser.new do |o|
  o.on("--app NAME") { |v| opts[:app] = v }
  o.on("--device URL") { |v| opts[:device] = v.chomp("/") }
  o.on("--cruby-only") { opts[:cruby_only] = true }
  o.on("--web URL") { |v| opts[:web] = v.end_with?("/") ? v : "#{v}/" }
  o.on("--cdp PORT") { |v| opts[:cdp] = v }
  o.on("--stage") { opts[:stage] = true }
  o.on("--unstage") { opts[:unstage] = true }
end.parse!

# The folder of an app: in fmruby-core, or the staged copy of a fmruby-web one
def app_dir(name)
  dir = DATA["apps"].fetch(name)["dir"]
  return File.join(STAGE, name) if dir.start_with?("fmruby-web:")
  File.join(CORE, dir)
end

if opts[:stage] || opts[:unstage]
  DATA["apps"].each do |name, a|
    next unless a["dir"].start_with?("fmruby-web:")
    dst = File.join(STAGE, name)
    FileUtils.rm_rf(dst)
    next if opts[:unstage]
    FileUtils.mkdir_p(File.dirname(dst))
    FileUtils.cp_r(File.join(WEB, a["dir"].sub("fmruby-web:", "")), dst)
    File.write(File.join(dst, "#{name}.app.toml"),
               "app_screen_name = \"rack #{name}\"\nrack = \"config.ru\"\nrack_port = 8080\n" \
               "launcher_visible = false\ndefault_window_width = 260\ndefault_window_height = 130\n" \
               "#{a['gems'] ? "large_memory = 1\n" : ''}")
    puts "staged #{dst}"
  end
  FileUtils.rm_rf(STAGE) if opts[:unstage] && Dir.exist?(STAGE) && Dir.empty?(STAGE)
  exit 0
end

abort "--app NAME" unless opts[:app]
abort "--device URL (or --web URL --cdp PORT, or --cruby-only)" unless opts[:device] || opts[:web] || opts[:cruby_only]
abort "--web needs --cdp PORT" if opts[:web] && !opts[:cdp]
name = opts[:app]
dir = app_dir(name)
abort "no folder #{dir} (--stage first?)" unless File.directory?(dir)
cases = DATA["cases"].select { |c| c["app"] == name }
compare = DATA["compare"]

def reset(dir, name)
  (DATA["apps"][name]["reset"] || []).each { |r| FileUtils.rm_rf(File.join(dir, r)) }
end

def free_port
  s = TCPServer.new("127.0.0.1", 0)
  port = s.addr[1]
  s.close
  port
end

def ask(base, c)
  uri = URI(base)
  path = c["path"] + (c["query"] ? "?#{c['query']}" : "")
  body = c["body"]
  req = Net::HTTPGenericRequest.new(c["method"], !body.nil?, c["method"] != "HEAD", path)
  (c["headers"] || {}).each { |k, v| req[k] = v }
  req["accept-encoding"] = "identity"
  req.body = body.b if body
  t0 = Process.clock_gettime(Process::CLOCK_MONOTONIC)
  res = Net::HTTP.start(uri.host, uri.port, read_timeout: 20) { |h| h.request(req) }
  ms = ((Process.clock_gettime(Process::CLOCK_MONOTONIC) - t0) * 1000).round(1)
  [res, ms]
end

# The browser build's mount path (--web), taken off its locations
$mount = ""

# A location as the app wrote it: WEBrick makes a relative one absolute
# (against the request's path), so both sides are put as a path
def location_path(loc, c)
  loc = loc.sub(%r{\Ahttps?://[^/]+}, "") if loc.match?(%r{\Ahttps?://})
  if loc.start_with?("/")
    loc = loc[$mount.length..] if !$mount.empty? && (loc == $mount || loc.start_with?("#{$mount}/") || loc.start_with?("#{$mount}?"))
    return loc.empty? ? "/" : loc
  end
  c["path"].sub(%r{[^/]*\z}, "") + loc
end

# An answer of web_ask.mjs, read as summary reads a Net::HTTP one
class WebAnswer
  attr_reader :code, :body

  # The app's links carry its mount path (SCRIPT_NAME, which Sinatra's url
  # puts in front): taken out of the body, and the length put right, so the
  # rest of the page compares byte for byte
  def initialize(h)
    @code = h["status"].to_s
    @body = h["body"].unpack1("m")
    @headers = h["headers"]
    return if $mount.empty?
    cut = @body.b.gsub($mount.b, "".b)
    return if cut == @body.b
    @body = cut
    @headers = @headers.merge("content-length" => cut.bytesize.to_s) if @headers["content-length"]
  end

  def [](k)
    @headers[k.downcase]
  end
end

def run_web(url, cdp, cases, compare)
  require "tempfile"
  f = Tempfile.new(["cases", ".json"])
  f.write(JSON.dump(cases))
  f.close
  out = IO.popen(["node", File.join(__dir__, "web_ask.mjs"), cdp.to_s, url, f.path], &:read)
  abort "web_ask.mjs failed" unless $?.success?
  lines = out.split("\n").map { |l| JSON.parse(l) }
  abort "web_ask.mjs: #{lines.size} answers for #{cases.size} cases" unless lines.size == cases.size
  cases.each_with_index.map do |c, i|
    res = WebAnswer.new(lines[i])
    [summary(res, c, compare), lines[i]["ms"], res]
  end
ensure
  f&.unlink
end

def summary(res, c, compare)
  b = (res.body || "").b
  h = {}
  compare.each { |k| h[k] = res[k] if res[k] }
  h["location"] = location_path(h["location"], c) if h["location"]
  s = { "status" => res.code.to_i, "headers" => h }
  if c["nobody"]
    # the length goes with the text that differs (the Ruby's name)
    h.delete("content-length")
    s["contains"] = (c["contains"] || []).map { |w| b.force_encoding("UTF-8").include?(w) }
  else
    s["body"] = "#{b.bytesize} #{Digest::SHA256.hexdigest(b)[0, 16]}"
  end
  s
end

def run_side(base, cases, compare)
  cases.map do |c|
    res, ms = ask(base, c)
    [summary(res, c, compare), ms, res]
  end
end

# CRuby: rackup in the folder
reset(dir, name)
port = free_port
log = File.join(CORE, "tmp", "rack_server_rackup.log")
FileUtils.mkdir_p(File.dirname(log))
# -rrack: this rackup reads config.ru before rack's autoloads are set up
# (Rack::ETag is not found without it)
# An app on the real gems (cases.json "gems": sinatra ...) runs on the
# versions fmruby-web pins (web/gems.json), the ones the board is given
# (tools/fmrb_sd_gems.rb): their lib/ ahead of what this PC has installed.
# Ruby's own library (the "ruby" entry) is CRuby's here.
libs = []
if (want = DATA["apps"][name]["gems"])
  require File.join(WEB, "web", "gems.rb")
  libs = FmrbGems.closure(want).reject { |g| g == "ruby" }.map { |g| File.join(FmrbGems.dir(g), "lib") }
end
rubyopt = (libs.map { |l| "-I#{l}" } + ["-rrack"]).join(" ")
pid = Process.spawn({ "RUBYOPT" => rubyopt }, "rackup", "-E", "none", "-s", "webrick", "-o", "127.0.0.1", "-p", port.to_s,
                    "config.ru", chdir: dir, out: log, err: log)
begin
  50.times do
    up = begin
      TCPSocket.new("127.0.0.1", port).close
      true
    rescue SystemCallError
      false
    end
    break if up
    sleep 0.1
  end
  sleep 0.2
  cruby = run_side("http://127.0.0.1:#{port}", cases, compare)
ensure
  Process.kill("TERM", pid)
  Process.wait(pid)
end

if opts[:cruby_only]
  cases.each_with_index do |c, i|
    puts "#{c['method']} #{c['path']} -> #{cruby[i][0].inspect}"
  end
  exit 0
end

reset(dir, name)
if opts[:web]
  $mount = URI(opts[:web]).path.chomp("/")
  device = run_web(opts[:web], opts[:cdp], cases, compare)
else
  device = run_side(opts[:device], cases, compare)
end

diffs = 0
cases.each_with_index do |c, i|
  a = cruby[i][0]
  b = device[i][0]
  same = a == b
  diffs += 1 unless same
  q = c["query"] ? "?#{c['query']}" : ""
  puts format("%-4s %-6s %-40s %s  cruby %6.1f ms  device %6.1f ms",
              same ? "same" : "DIFF", c["method"], "#{c['path']}#{q}"[0, 40], a["status"], cruby[i][1], device[i][1])
  next if same
  puts "     cruby:  #{a.inspect}"
  puts "     device: #{b.inspect}"
end
reset(dir, name)
puts "#{name}: #{cases.size - diffs} of #{cases.size} the same"
exit(diffs.zero? ? 0 : 1)
