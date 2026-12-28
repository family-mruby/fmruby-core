# Makes the app of arm6_probe.app.rb in a directory, to be put into the board's
# /app/usr (or the simulation's).
#   ruby push.rb APPS_ARM_PILOT_DIR OUT_DIR
require "fileutils"
from, out = ARGV
dir = File.join(out, "arm6")
FileUtils.mkdir_p(dir)
FileUtils.cp(File.join(__dir__, "arm6_probe.app.rb"), File.join(dir, "arm6.app.rb"))
FileUtils.cp(%w[solids.rb shapes.rb picture.rb face_data.rb faces.rb shown.rb triangles.rb].map { |f| File.join(from, f) }, dir)
File.write(File.join(dir, "arm6.app.toml"), <<~TOML)
  app_handle_name = "arm6"
  app_screen_name = "Arm 6"
  default_window_mode = "window"
  default_window_width = 200
  default_window_height = 150
  resizable = 1
  fullscreen_hires = true
TOML
