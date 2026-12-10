# The robot's brain: the only file you write. The guide is README.ja.md
# (Japanese) or README.md in /app/game/robo_explorer/ (open it from the
# File Manager).
#
# robo_pilot requires it; start robo_pilot again after editing it. All the
# robot can know is state, and all it can do is answer with a command.
#
# state (a Hash, string keys):
#   "x","y"   where it is            "front"  the cell ahead ("floor"/"wall"/
#   "dir"     facing ("N"/"E"/"S"/"W")          "key"/"door"/"goal")
#   "goal"    where the goal is (8 directions)  "keys"  keys it holds
#   "done"    reached the goal       "steps"  moves so far
#   "view"    the corridor ahead: [wall on the left, wall on the right,
#             what is in that cell], nearest first (5 at most). Walls are
#             1/0, things the same words as front. A list that ends on a
#             floor has a wall after it.
#
# Commands (return a Hash; nil does nothing):
#   { "op" => "move" }                 one cell forward
#   { "op" => "turn", "to" => "L" }    turn left ("R": right)
#   { "op" => "wait" }                 wait one turn
#   { "op" => "reset" }                start over (when stuck)
#
# A reset (R or the reset command) puts the world back and makes a new
# MyPilot (instance variables are gone): nothing learnt carries over.

class MyPilot
  def initialize
    @mode = :try_right
  end

  # A key was pressed. A command returned is sent.
  def on_key(scancode, state)
    return { "op" => "move" }               if scancode == FmrbConst::KEY_UP
    return { "op" => "turn", "to" => "L" }  if scancode == FmrbConst::KEY_LEFT
    return { "op" => "turn", "to" => "R" }  if scancode == FmrbConst::KEY_RIGHT
    return { "op" => "wait" }               if scancode == FmrbConst::KEY_DOWN
    return { "op" => "reset" }              if scancode == FmrbConst::KEY_R
    nil
  end

  # Called every 0.2 s while it drives itself (S starts and stops it).
  # nil does nothing.
  #
  # The sample: the right-hand rule. Keep your right hand on the wall and
  # you walk every corridor of this maze in the end. Two steps:
  #   1. first turn right (go right when it is open)
  #   2. while the way ahead is blocked turn left; when it opens, move;
  #      after a move, back to 1
  # Without a key, take a door for a wall too (or it bumps into a door that
  # will not open for ever). @mode remembers which of 1 and 2 it is at.
  def think(state)
    front = state["front"]
    blocked = front == "wall" || (front == "door" && state["keys"] == 0)
    if @mode == :try_right
      @mode = :look
      return { "op" => "turn", "to" => "R" }
    end
    if blocked
      { "op" => "turn", "to" => "L" }
    else
      @mode = :try_right
      { "op" => "move" }
    end
  end

  # The answer to a command. result["ok"] false: result["reason"] says why.
  def on_result(result, state)
  end
end
