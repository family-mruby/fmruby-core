# start.rb SRC DST NAME: a copy that tells how long it takes from its first line to the first on_update, and the pool then
require "fileutils"
src, dst, name = ARGV
FileUtils.rm_rf(dst); FileUtils.mkdir_p(dst)
Dir["#{src}/*.{rb,toml,png}"].each { |f| FileUtils.cp(f, dst + "/" + File.basename(f).sub(/^arm_pilot\./, "#{name}.")) }
m = "#{dst}/#{name}.app.rb"; s = File.read(m)
s = "P_T0 = Machine.uptime_us\n" + s
s.sub!("  def on_update\n", "  def on_update\n    unless @p_told\n      @p_told = true\n      t = Machine.uptime_us - P_T0\n      GC.start\n      File.open('/tmp/start.txt', 'a') { |f| f.puts \"#{name} \#{t / 1000} ms, live \#{FmrbApp.pool_used / 1024} KB\" }\n    end\n") or abort
File.write(m, s)
t = File.read("#{dst}/#{name}.app.toml")
File.write("#{dst}/#{name}.app.toml", t.sub('app_screen_name = "Arm Pilot"', "app_screen_name = \"Arm #{name}\"").sub(/app_id = .*/, "app_id = \"#{name}\""))
