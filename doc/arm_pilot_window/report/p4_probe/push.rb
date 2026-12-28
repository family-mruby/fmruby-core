# Makes the two apps of arm4_probe.app.rb in a directory, to be put into the
# board's /app/usr (or the simulation's).
#   ruby push.rb APPS_ARM_PILOT_DIR OUT_DIR
require "fileutils"
from, out = ARGV
%w[m n].each do |k|
  dir = File.join(out, "arm4_#{k}")
  FileUtils.mkdir_p(dir)
  FileUtils.cp(File.join(__dir__, "arm4_probe.app.rb"), File.join(dir, "arm4_#{k}.app.rb"))
  FileUtils.cp(%w[solids.rb shapes.rb picture.rb].map { |f| File.join(from, f) }, dir)
  File.write(File.join(dir, "arm4_#{k}.app.toml"), <<~TOML)
    app_handle_name = "arm4_#{k}"
    app_screen_name = "Arm 4 #{k}"
    default_window_mode = "window"
    default_window_width = 200
    default_window_height = 150
    resizable = 1
    fullscreen_hires = true
  TOML
end
