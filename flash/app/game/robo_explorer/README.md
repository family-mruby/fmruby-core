# RoboExplorer

A maze robot that you drive from your own program. Three apps come in this
one install:

- **RoboExplorer**: the world. The robot takes no keys here; it obeys
  commands that arrive over Pub/Sub ("robo/cmd") and tells its state
  ("robo/state") and the answer to each command ("robo/result").
- **RoboPilot**: a pilot in Ruby. Its brain is `my_pilot.rb`.
- **RoboPilot.py**: the same pilot in Python. Its brain is `my_pilot.py`.

This guide comes with the app, at `/app/game/robo_explorer/README.md` on the
board (README.ja.md in Japanese): open it from the File Manager and it shows
in PicoRabbit+.

Open RoboExplorer and one of the pilots side by side. The arrow keys drive
the robot by hand, R starts over and S lets the pilot drive itself with
`think`. To make the robot smarter, edit `my_pilot.rb` (or `my_pilot.py`)
in `/app/game/robo_explorer/` and start the pilot again. The comments at the
top of each file list what `state` holds and the commands you can return.

Updating the app from the App Store puts the sample `my_pilot` files back;
keep a copy of yours in `/home` before you update.
