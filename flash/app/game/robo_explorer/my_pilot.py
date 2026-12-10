# The robot's brain (Python): the only file you write. The guide is README.ja.md
# (Japanese) or README.md in /app/game/robo_explorer/ (open it from the
# File Manager).
#
# robo_pilot_py imports it; start robo_pilot_py again after editing it. All the
# robot can know is state, and all it can do is answer with a command.
#
# state (a dict, string keys):
#   "x","y"   where it is            "front"  the cell ahead ("floor"/"wall"/
#   "dir"     facing ("N"/"E"/"S"/"W")          "key"/"door"/"goal")
#   "goal"    where the goal is (8 directions)  "keys"  keys it holds
#   "done"    reached the goal       "steps"  moves so far
#   "view"    the corridor ahead: [wall on the left, wall on the right,
#             what is in that cell], nearest first (5 at most). Walls are
#             1/0, things the same words as front. A list that ends on a
#             floor has a wall after it.
#
# Commands (return a dict; None does nothing):
#   {"op": "move"}                     one cell forward
#   {"op": "turn", "to": "L"}          turn left ("R": right)
#   {"op": "wait"}                     wait one turn
#   {"op": "reset"}                    start over (when stuck)
#
# A reset (R or the reset command) puts the world back and makes a new
# MyPilot (its attributes are gone): nothing learnt carries over.
#
# This file is imported, so FmrbApp, FmrbGfx and Log are not seen here:
# only the state it is given and the constants written below.

# Key numbers (HID Usage IDs): the same in the simulator and on a board.
KEY_R = 0x15
KEY_RIGHT = 0x4F
KEY_LEFT = 0x50
KEY_DOWN = 0x51
KEY_UP = 0x52


class MyPilot:
    def __init__(self):
        self.mode = "try_right"

    # A key was pressed. A command returned is sent.
    def on_key(self, scancode, state):
        if scancode == KEY_UP:
            return {"op": "move"}
        if scancode == KEY_LEFT:
            return {"op": "turn", "to": "L"}
        if scancode == KEY_RIGHT:
            return {"op": "turn", "to": "R"}
        if scancode == KEY_DOWN:
            return {"op": "wait"}
        if scancode == KEY_R:
            return {"op": "reset"}
        return None

    # Called at a steady interval while it drives itself (S starts and
    # stops it). None does nothing.
    #
    # The sample: the right-hand rule. Keep your right hand on the wall and
    # you walk every corridor of this maze in the end. Two steps:
    #   1. first turn right (go right when it is open)
    #   2. while the way ahead is blocked turn left; when it opens, move;
    #      after a move, back to 1
    # Without a key, take a door for a wall too (or it bumps into a door that
    # will not open for ever). self.mode remembers which of 1 and 2 it is at.
    def think(self, state):
        front = state["front"]
        blocked = front == "wall" or (front == "door" and state["keys"] == 0)
        if self.mode == "try_right":
            self.mode = "look"
            return {"op": "turn", "to": "R"}
        if blocked:
            return {"op": "turn", "to": "L"}
        self.mode = "try_right"
        return {"op": "move"}

    # The answer to a command. result["ok"] False: result["reason"] says why.
    def on_result(self, result, state):
        pass
