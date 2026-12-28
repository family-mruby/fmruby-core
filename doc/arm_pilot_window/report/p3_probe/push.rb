# Makes the three apps of arm3d_probe.app.rb in a directory, to be put into the
# board's /app/usr (or the simulation's).
#   ruby push.rb APPS_ARM_PILOT_DIR OUT_DIR
require "fileutils"
from, out = ARGV
%w[a b c].each do |k|
  dir = File.join(out, "arm3d_#{k}")
  FileUtils.mkdir_p(dir)
  FileUtils.cp(File.join(__dir__, "arm3d_probe.app.rb"), File.join(dir, "arm3d_#{k}.app.rb"))
  FileUtils.cp([File.join(from, "solids.rb"), File.join(from, "picture.rb"), File.join(__dir__, "solids_plain.rb")], dir)
  File.write(File.join(dir, "arm3d_#{k}.app.toml"), <<~TOML)
    app_handle_name = "arm3d_#{k}"
    app_screen_name = "Arm 3D #{k}"
    default_window_mode = "window"
    default_window_width = 200
    default_window_height = 150
    resizable = 1
    fullscreen_hires = true
    #{k != 'c' ? 'native = "off"' : ''}
  TOML
end
