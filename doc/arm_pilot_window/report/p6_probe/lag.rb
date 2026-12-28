# lag.rb FILE: how long after a reading came the picture shows it (the time of the readings at the shown angle), and how even it goes
ls = File.readlines(ARGV[0]).map(&:split)
g = Hash.new { |h, k| h[k] = [[], [], [], 0, 0] }
p = nil
ls.each do |x|
  p = x if x[0] == "P"
  next unless x[0] == "H" && p
  h = x[1..].map { |y| y.split(":").map(&:to_f) }; q = p[4..].map { |y| y.split(":").map(&:to_f) }
  next if h.size < 6 || (h[-1][1] - h[0][1]).abs < 5
  r = g[[p[2].to_i > 300 ? "full" : "window", %w[top lines solid][p[1].to_i], p[3]]]
  r[4] += 1
  q.each_cons(2) do |a, b|
    i = h.each_cons(2).find { |c, d| c[1] != d[1] && (b[1] - c[1]) * (b[1] - d[1]) <= 0 && c[0] >= h[1][0] } or next
    r[0] << b[0] - (i[0][0] + (i[1][0] - i[0][0]) * (b[1] - i[0][1]) / (i[1][1] - i[0][1]))
    r[1] << b[0] - a[0]
    v = (h[-1][1] - h[1][1]).abs / (h[-1][0] - h[1][0])
    r[2] << (b[1] - a[1]).abs / v / (b[0] - a[0])
  end
end
g.sort.each do |k, r|
  next if r[0].empty?
  m = ->(a) { a.sum / a.size }; s = r[0].sort; e = m[r[2]]
  puts format("%-20s %2d steers %3d pictures, every %3.0f ms; behind the reading: mean %3.0f median %3.0f max %3.0f ms; speed of the picture %.2f +- %.2f, stands still %d%%", k.join(" "), r[4], s.size, m[r[1]], m[s], s[s.size / 2], s[-1], e, Math.sqrt(r[2].sum { |x| (x - e)**2 } / r[2].size), 100 * r[2].count { |x| x < 0.15 } / r[2].size)
end
