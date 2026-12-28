g = File.readlines(ARGV[0]).map { |l| l.split }
key = ->(v, w, way = nil) { [w.to_i > 300 ? "full" : "window", %w[top lines solid][v.to_i], way].compact }
g.select { |x| x[0] == "J" }.group_by { |x| key[x[1], x[2], x[4]] }.sort.each do |k, l|
  t = l.flat_map { |x| x[5..].map(&:to_i).each_cons(2).map { |a, b| b - a } }.sort; next if t.empty?
  puts format("%s: %d steers, n %d mean %.1f median %d p99 %d max %d, >50: %d >100: %d, >150: %d, >300: %d, held back: %d", k.join(" "), l.size, t.size, t.sum / t.size.to_f, t[t.size / 2], t[(t.size * 0.99).to_i], t[-1], *[50, 100, 150, 300].map { |m| t.count { |x| x > m } }, l.sum { |x| x[3].to_i })
end
g.select { |x| x[0] == "E" }.group_by { |x| key[x[1], x[2]] }.sort.each { |k, l| t = l.map { |x| x[3].to_f }.sort; puts format("%s: event to first jog out: mean %.1f median %.1f max %.1f ms", k.join(" "), t.sum / t.size, t[t.size / 2], t[-1]) }
g.select { |x| x[0] == "P" }.group_by { |x| key[x[1], x[2], x[3]] }.sort.each do |k, l|
  r = l.map { |x| x[4..].map { |y| y.split(":").map(&:to_f) } }.select { |x| x.size > 4 }; next if r.empty?
  # while it turns: lag of the shown angle behind the newest heard, in ms by the mean speed; the steps
  lag = []; steps = []; ms = []
  r.each do |x|
    v = ((x[-1][1] - x[0][1]) / (x[-1][0] - x[0][0])).abs; next if v < 0.005
    x.each { |_, a, b| lag << (b - a).abs / v }
    x.each_cons(2) { |a, b| ms << b[0] - a[0]; steps << (b[1] - a[1]).abs / v }
  end
  next if ms.empty?
  m = steps.sum / steps.size
  puts format("%s: a picture every %.0f ms (max %.0f), behind the newest reading %.0f ms, step %.0f ms +- %.0f, no step in %d of %d", k.join(" "), ms.sum / ms.size, ms.max, lag.sum / lag.size, m, Math.sqrt(steps.sum { |x| (x - m)**2 } / steps.size), steps.count { |x| x < 5 }, steps.size)
end
m = g.select { |x| x[0] == "M" }; puts "pool: most #{m.map { |x| x[1].to_i }.max / 1024} of #{m.map { |x| x[2].to_i }.max / 1024} KB"
