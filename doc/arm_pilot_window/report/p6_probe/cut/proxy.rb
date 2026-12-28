# proxy.rb LISTEN TARGET CTL: a TCP way to the router that can be held up. CTL (a file) says open, stall or cut.
# stall: nothing passes, everything is kept and passes later, as WiFi does; cut: connections end and none is taken.
require "socket"
$ctl = ARGV[2]
File.write($ctl, "open")
def mode = File.read($ctl).strip
srv = TCPServer.new("127.0.0.1", ARGV[0].to_i)
pairs = []
Thread.new { loop { sleep 0.005; if mode == "cut" then pairs.each { |s| s.close rescue nil }; pairs.clear end } }
loop do
  a = srv.accept
  if mode == "cut" then a.close; next end
  b = TCPSocket.new("127.0.0.1", ARGV[1].to_i)
  [a, b].each { |s| s.setsockopt(Socket::IPPROTO_TCP, Socket::TCP_NODELAY, 1) }
  pairs << a << b
  [[a, b], [b, a]].each { |x, y| Thread.new { loop { d = x.readpartial(65536); sleep 0.002 while mode == "stall"; y.write(d) } rescue [x, y].each { |s| s.close rescue nil } } }
end
