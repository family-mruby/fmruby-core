# resp.rb IP [presses]: presses of an arrow with the app in front, as the view is: until motion.rb has the first jog,
# until the twin turns, after letting go until it rests, and the stop key. The twin's own calls are asked, not its topic.
require_relative "rig"
r = Rig.new(ARGV[0]); n = (ARGV[1] || 12).to_i
$m = r.motion.async; $b = r.body.async; $r = r
K = r.instance_variable_get(:@k)
$fm = $fb = nil; $ms = []; $bs = []
def go(s)
  t = Time.now.to_f + s
  while Time.now.to_f < t
    $r.run(0.001)
    if $fm.nil? then $fm = [Time.now.to_f, $m.state]
    elsif $fm[1].done? then ($ms << [Time.now.to_f, $fm[1].value["status"]]) rescue p($!); $fm = nil end
    if $fb.nil? then $fb = [Time.now.to_f, $b.state]
    elsif $fb[1].done? then ($bs << [Time.now.to_f, K.tool($fb[1].value["angles"])]) rescue p($!); $fb = nil end
  end
end
def rests(r, t)
  e = $bs.last[1]; l = $bs.reverse.find { |x| x[0] >= t && r.far(x[1], e) > 0.1 }; a = $bs.find { |x| x[0] >= t }
  [l ? ((l[0] - t) * 1000).round : 0, r.far(a[1], e).round(1)]
end
def tell(name, v) = (s = v.compact.sort; puts format("  %-26s mean %5.1f  median %5.1f  max %5.1f  (n %d)", name, s.sum / s.size.to_f, s[s.size / 2], s[-1], s.size))
srand 1
r.ready; go 0.5
got = []; moves = []; rest = []; far = []; first = [];
n.times do |i|
  k = i.odd? ? "right" : "left"; p0 = $bs.last[1]
  t = r.down(k); go 0.8
  a = $ms.find { |x| x[0] >= t && x[1] == "moving" }; got << (a && (a[0] - t) * 1000)
  a = $bs.find { |x| x[0] >= t && r.far(x[1], p0) > 0.2 }; moves << (a && (a[0] - t) * 1000)
  t = r.up(k); go 0.65 + rand * 0.1
  x = rests(r, t); rest << x[0]; far << x[1]
end
tell "press to motion.rb (ms)", got; tell "press to the arm (ms)", moves; tell "let go to rest (ms)", rest; tell "let go to rest (mm)", far
rest = []; far = []
n.times do |i|
  k = i.odd? ? "right" : "left"
  r.down(k); go 0.6 + rand * 0.1; t = r.down("space"); go 0.5; r.up("space"); x = rests(r, t); rest << x[0]; far << x[1]
  w = $bs.last[1]; go 0.1; puts "  !! moves on after stop" if r.far(w, $bs.last[1]) > 0.3
  r.up(k); go 0.45
end
tell "stop key to rest (ms)", rest; tell "stop key to rest (mm)", far
