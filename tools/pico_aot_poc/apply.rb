# Puts the M0 probe into the build, or takes it out again:
#   ruby tools/pico_aot_poc/apply.rb on|off      (in fmruby-core)
require "fileutils"
PORT = "lib/gems/picoruby-fmrb-fft/ports/esp32"
MIRROR = "components/picoruby-esp32/picoruby/mrbgems/picoruby-fmrb-fft/ports/esp32"
FILES = %w[paot_probe.c paot_kernels.c paot_kernels.h]
BIND = "#{PORT}/fft_binding.c"
CALL = "    { extern void paot_probe_init(mrb_state *); paot_probe_init(mrb); } /* paot M0 */\n"
CMAKE = "components/picoruby-esp32/CMakeLists.txt"
REQ = "        esp_mm # paot M0\n"
src = File.read(BIND).sub(CALL, "")
cm = File.read(CMAKE).sub(REQ, "")
if ARGV[0] == "on"
  FILES.each { |f| FileUtils.cp("tools/pico_aot_poc/#{f}", PORT) }
  src.sub!("void mrb_fmrb_fft_init(mrb_state *mrb)\n{\n") { |m| m + CALL } or abort "binding changed"
  cm.sub!(/^        esp_psram\n/) { |m| m + REQ } or abort "CMakeLists changed"
else
  [PORT, MIRROR].each { |d| FILES.each { |f| FileUtils.rm_f("#{d}/#{f}") } }
end
File.write(BIND, src)
File.write(CMAKE, cm)
