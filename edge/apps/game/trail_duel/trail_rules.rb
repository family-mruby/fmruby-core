# trail_rules.rb - the rules of Trail Duel, without a screen, a clock or a pad,
# so that a test on the PC can load them (edge/tools/trail_rules_test.rb).
#
# Two players, 0 and 1, run over a board of cells and leave a trail that stays
# for the round. Who runs into the edge or a trail has lost it; when both do in
# the same step, nobody has won.

class TrailRules
  UP    = 0
  RIGHT = 1
  DOWN  = 2
  LEFT  = 3
  DX = [0, 1, 0, -1]
  DY = [-1, 0, 1, 0]

  TURNS = 2        # turns that wait, one for each of the next steps
  CPU_LOOK = 12    # how many cells the computer looks ahead

  attr_reader :cols, :rows

  def initialize(cols, rows, seed = 1)
    @cols = cols
    @rows = rows
    @seed = seed % 65537
    @seed = 1 if @seed == 0
    start_round
  end

  # The two start a quarter in from their sides, on different rows.
  def start_round
    @cells = Array.new(@cols * @rows, 0)
    @x = [@cols / 4, @cols - 1 - @cols / 4]
    @y = [@rows / 3, @rows - 1 - @rows / 3]
    @dir = [RIGHT, LEFT]
    @turns = [[], []]
    @trail = [[], []]
    @crashed = [false, false]
    occupy(0)
    occupy(1)
  end

  def x(player)
    @x[player]
  end

  def y(player)
    @y[player]
  end

  # Where the player will be heading once the waiting turns are taken.
  def heading(player)
    waiting = @turns[player]
    waiting.length > 0 ? waiting[waiting.length - 1] : @dir[player]
  end

  def crashed?(player)
    @crashed[player]
  end

  # The cells the player has been on, oldest first, as y * cols + x.
  def trail(player)
    @trail[player]
  end

  # A turn for one of the next steps. The direction already taken and the one
  # straight back are ignored, measured against the turn before this one, so
  # that two quick turns within a step both count. True when it was accepted.
  def turn(player, dir)
    last = heading(player)
    return false if dir == last || dir == (last + 2) % 4
    return false if @turns[player].length >= TURNS
    @turns[player] << dir
    true
  end

  # Both go one cell on. nil while the round goes on, then the winner, or -1
  # when both crashed.
  def step
    take_turn(0)
    take_turn(1)
    x0 = @x[0] + DX[@dir[0]]
    y0 = @y[0] + DY[@dir[0]]
    x1 = @x[1] + DX[@dir[1]]
    y1 = @y[1] + DY[@dir[1]]
    # The same cell at the same time: nobody was there first.
    meet = x0 == x1 && y0 == y1
    @crashed[0] = meet || !free?(x0, y0)
    @crashed[1] = meet || !free?(x1, y1)
    move(0, x0, y0) unless @crashed[0]
    move(1, x1, y1) unless @crashed[1]
    return -1 if @crashed[0] && @crashed[1]
    return 1 if @crashed[0]
    return 0 if @crashed[1]
    nil
  end

  def free?(x, y)
    x >= 0 && x < @cols && y >= 0 && y < @rows && @cells[y * @cols + x] == 0
  end

  # The computer's turn, once before every step. It turns away late now and
  # then and does not see that it shuts itself in, so it can be beaten.
  def cpu_turn(player)
    dir = @dir[player]
    left = (dir + 3) % 4
    right = (dir + 1) % 4
    ahead = open_cells(player, dir)
    to_left = open_cells(player, left)
    to_right = open_cells(player, right)
    side = to_left > to_right ? left : right
    longest = to_left > to_right ? to_left : to_right
    if ahead <= random(4)
      turn(player, side) if longest > ahead
    elsif random(30) == 0 && longest > 6
      turn(player, side)
    end
  end

  private

  def take_turn(player)
    @dir[player] = @turns[player].shift if @turns[player].length > 0
  end

  def move(player, x, y)
    @x[player] = x
    @y[player] = y
    occupy(player)
  end

  def occupy(player)
    cell = @y[player] * @cols + @x[player]
    @cells[cell] = player + 1
    @trail[player] << cell
  end

  def open_cells(player, dir)
    x = @x[player] + DX[dir]
    y = @y[player] + DY[dir]
    n = 0
    while n < CPU_LOOK && free?(x, y)
      n += 1
      x += DX[dir]
      y += DY[dir]
    end
    n
  end

  # 0 ... n - 1, the same row of numbers for the same seed.
  def random(n)
    @seed = (@seed * 75 + 74) % 65537
    @seed % n
  end
end
