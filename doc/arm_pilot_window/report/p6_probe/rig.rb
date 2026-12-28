TOP = File.expand_path("../../../../..", __dir__)
$LOAD_PATH.unshift "#{TOP}/asterism/lib", "#{TOP}/asterism-zenoh/lib"
require "asterism"; require "socket"; require "securerandom"; require "base64"
require "#{TOP}/asterism/examples/arm/lib/kinematics"
$stdout.sync = true
# The board (its remote control) and the arm (a router on this machine) at once.
class Rig
  K = { "left" => 0x50, "right" => 0x4F, "up" => 0x52, "down" => 0x51, "space" => 0x2C, "f11" => 0x44, "v" => 0x19, "a" => 0x04, "b" => 0x05, "h" => 0x0B, "r" => 0x15, "f" => 0x09 }
  attr_reader :rec, :last, :body, :motion
  def initialize(ip)
    @k = Arm::Kinematics.new
    @s = TCPSocket.new(ip, 80); @s.setsockopt(Socket::IPPROTO_TCP, Socket::TCP_NODELAY, 1)
    @s.write("GET /ws HTTP/1.1\r\nHost: #{ip}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: #{Base64.strict_encode64(SecureRandom.random_bytes(16))}\r\nSec-WebSocket-Version: 13\r\n\r\n")
    abort "no ws" unless @s.readline.include?("101")
    loop { break if @s.readline.strip.empty? }
    @net = Asterism.connect("tcp/127.0.0.1:7447", node: "probe", app: "chk"); @rec = []
    @net.subscribe("twin/arm/state") { |s| @last = s; @rec << [Time.now.to_f, @k.tool(s["angles"]), s["job"]] }
    @motion = @net["twin_motion/arm/motion"]; @body = @net["twin/arm/body"]; run 0.5
  end
  def run(s) = (t = Time.now.to_f + s; (@net.poll; sleep 0.002) while Time.now.to_f < t)
  def send_ws(p) = (m = SecureRandom.random_bytes(4); @s.write([0x82, 0x80 | p.bytesize].pack("C2") + m + p.bytes.each_with_index.map { |b, i| b ^ m.getbyte(i % 4) }.pack("C*")); Time.now.to_f)
  def down(k, mod = 0) = send_ws([3, 1, K.fetch(k), mod].pack("C4"))
  def up(k, mod = 0) = send_ws([3, 0, K.fetch(k), mod].pack("C4"))
  def tap(k, mod = 0) = (t = down(k, mod); run 0.08; up(k, mod); t)
  def click(x, y) = (send_ws([2, x, y, 1, 1].pack("Cs<s<C2")); run 0.06; send_ws([2, x, y, 1, 0].pack("Cs<s<C2")))
  def far(a, b) = Math.sqrt(a.zip(b).sum { |x, y| (x - y)**2 }) * 1000
  def rest(t)
    e = @rec.last[1]; r = @rec.select { |x| x[0] >= t }; l = r.reverse.find { |x| far(x[1], e) > 0.1 }
    [l ? ((l[0] - t) * 1000).round : 0, r.empty? ? 0 : far(r[0][1], e).round(1)]
  end
  def ready = (@body.move([17.97, -15.19, -82.25, 7.44, 0.0, 17.97], speed: 60); run 0.2; run 0.05 until @last["job"]["done"]; run 0.6)
end
