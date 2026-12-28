# long.rb IP N: N steers of 1.8 s, left and right by turns
require_relative "rig"
r = Rig.new(ARGV[0]); r.ready
ARGV[1].to_i.times { |i| k = i.odd? ? "right" : "left"; r.down(k); r.run(1.8); r.up(k); r.run(0.7) }
