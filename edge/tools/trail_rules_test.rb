# trail_rules_test.rb - the rules of Trail Duel on the PC (rake edge:worker:test).
#
#   ruby edge/tools/trail_rules_test.rb

require_relative "../apps/game/trail_duel/trail_rules"

$failures = 0
def check(what, expected, got)
  ok = expected == got
  $failures += 1 unless ok
  puts "  #{ok ? 'ok  ' : 'FAIL'} #{what}#{ok ? '' : ": #{got.inspect} instead of #{expected.inspect}"}"
end

R = TrailRules

puts "the rules of Trail Duel"
game = R.new(20, 12)
check "they start apart, facing each other", [5, 4, R::RIGHT, 14, 7, R::LEFT],
      [game.x(0), game.y(0), game.heading(0), game.x(1), game.y(1), game.heading(1)]
check "straight back is ignored", false, game.turn(0, R::LEFT)
check "so is the way it goes", false, game.turn(0, R::RIGHT)
game.step
check "a step is one cell", [6, 4, 13, 7], [game.x(0), game.y(0), game.x(1), game.y(1)]

game.turn(0, R::UP)
check "two quick turns are both kept", true, game.turn(0, R::LEFT)
check "a third is not", false, game.turn(0, R::DOWN)
check "and turn only their player", [R::LEFT, R::LEFT], [game.heading(0), game.heading(1)]
game.step
at = [game.x(0), game.y(0)]
game.step
check "one a step", [[6, 3], [5, 3]], [at, [game.x(0), game.y(0)]]
check "the trail has every cell", [[5, 4], [6, 4], [6, 3], [5, 3]], game.trail(0).map { |c| [c % 20, c / 20] }

game = R.new(20, 12)
steps = 0
winner = nil
game.turn(1, R::UP)
winner = game.step while winner.nil? && (steps += 1) < 100
check "the edge ends the round for who hits it", [0, false, true], [winner, game.crashed?(0), game.crashed?(1)]

# 2P goes up to 1P's row and along the trail 1P left there.
game = R.new(20, 12)
4.times { game.step }
game.turn(1, R::UP)
winner = nil
3.times { winner ||= game.step }
check "a trail does too", 0, winner

# On one row, an even and an odd number of cells between them.
[[20, 9], [21, 9]].each do |cols, rows|
  game = R.new(cols, rows)
  game.instance_variable_set(:@y, [4, 4])
  winner = nil
  30.times { winner = game.step if winner.nil? }
  check "head on is a draw (#{cols} columns)", -1, winner
end

results = (1..40).map do |seed|
  game = R.new(70, 36, seed)
  winner = nil
  steps = 0
  while winner.nil? && steps < 70 * 36
    game.cpu_turn(0)
    game.cpu_turn(1)
    winner = game.step
    steps += 1
  end
  [winner, steps]
end
check "the computer's rounds end", true, results.none? { |w, _| w.nil? }
check "and it does not just run into the edge", true, results.sum { |_, s| s } / 40 > 60
check "both sides win some", [0, 1], results.map(&:first).uniq.reject { |w| w == -1 }.sort

abort "trail_rules_test: #{$failures} failed" if $failures > 0
puts "trail_rules_test: all passed"
