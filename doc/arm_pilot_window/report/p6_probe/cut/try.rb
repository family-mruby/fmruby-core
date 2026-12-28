# try.rb RUNDIR: held and let go while the way is held up; what comes after it is open again
A = File.expand_path("../../../../../..", __dir__)
$LOAD_PATH.unshift("#{A}/asterism/lib", "#{A}/asterism-zenoh/lib")
require "asterism"
D = __dir__
$run = ARGV[0]
net = Asterism.connect("tcp/127.0.0.1:7547", node: "watch", app: "w")
$pos = []
net.subscribe("twin/arm/state") { |s| $pos << [Time.now.to_f, s["angles"]] }
Thread.new { loop { net.poll; sleep 0.002 } }
$stdout.sync = true
def input(*a) = system("ruby", "#{A}/tools/fmrb_native.rb", "--run-dir", $run, "input", *a, out: File::NULL)
def ctl(s) = (File.write("#{D}/ctl", s); Time.now.to_f)
def jogs = File.readlines("#{D}/jogs.txt").map { |l| t, v = l.split; [t.to_f, v] }
def moved(from, to)
  l = $pos.select { |t, _| t >= from && t <= to }.map(&:last)
  l.size < 2 ? 0.0 : l.map { |a| a.zip(l[0]).map { |x, y| (x - y).abs }.max }.max
end
[["stall", 1500, true], ["stall", 1500, false], ["cut", 3000, true], ["cut", 3000, false], ["cut", 12000, true]].each_with_index do |(way, ms, letgo), i|
  k = i.odd? ? "left" : "right"
  input("keydown", k); sleep 0.7
  t0 = ctl(way)
  if letgo then sleep 0.5; input("keyup", k); sleep [ms / 1000.0 - (Time.now.to_f - t0), 0].max else sleep ms / 1000.0 end
  t1 = ctl("open"); sleep(way == "cut" ? 10 : 2.5)
  t2 = Time.now.to_f
  j = jogs.select { |t, _| t >= t1 && t <= t2 }
  nz = j.reject { |_, v| v == "0.0,0.0,0.0" }
  lump = nz.select { |t, _| t < nz[0][0] + 0.05 }.size unless nz.empty?
  puts format("%-5s %5d ms, %s: last jog before %.0f ms after the start; after it opened %d jogs (%d in the first 50 ms%s), last one a zero: %s; joints moved while shut %.2f deg, after %.2f deg, in the last second %.2f",
              way, ms, letgo ? "let go meanwhile" : "held all the time", ((jogs.select { |t, _| t < t1 }.last[0]) - t0) * 1000, j.size, lump.to_i, nz.empty? ? "" : ", from #{((nz[0][0] - t1) * 1000).round} ms, until #{((nz[-1][0] - t1) * 1000).round} ms", j.empty? ? "-" : j[-1][1] == "0.0,0.0,0.0", moved(t0 + 0.6, t1), moved(t1, t2), moved(t2 - 1, t2))
  input("keyup", k); sleep 2
end
