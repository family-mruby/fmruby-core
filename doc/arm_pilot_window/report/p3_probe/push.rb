# Makes the three apps of arm3d_probe.app.rb in a directory, to be put into the
# board's /app/usr (or the simulation's). solids.rb and picture.rb are those of
# arm_pilot as they were then: its picture was made anew with the firmware's
# fill_meshes since (../p4.md), and these stay for the comparison.
#   ruby push.rb OUT_DIR
require "fileutils"
out = ARGV.fetch(0)
%w[a b c].each do |k|
  dir = File.join(out, "arm3d_#{k}")
  FileUtils.mkdir_p(dir)
  FileUtils.cp(File.join(__dir__, "arm3d_probe.app.rb"), File.join(dir, "arm3d_#{k}.app.rb"))
  FileUtils.cp(%w[solids.rb picture.rb solids_plain.rb].map { |f| File.join(__dir__, f) }, dir)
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
