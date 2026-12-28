# Puts the hand-written C into the firmware's build, or takes it out again:
#   ruby hand_apply.rb on|off
# Then: rake build:esp32. Nothing of it is to be committed.
require "fileutils"
Dir.chdir(File.expand_path("../../../..", __dir__))
PORT = "lib/gems/picoruby-fmrb-fft/ports/esp32"
MIRROR = "components/picoruby-esp32/picoruby/mrbgems/picoruby-fmrb-fft/ports/esp32"
FILES = %w[hand_checked.c hand_packed.c hand_tables.h]
BIND = "#{PORT}/fft_binding.c"
CALL = "    { extern void hand_checked_init(mrb_state *), hand_packed_init(mrb_state *);\n" \
       "      hand_checked_init(mrb); hand_packed_init(mrb); } /* arm3d probe */\n"
src = File.read(BIND).sub(CALL, "")
if ARGV[0] == "on"
  FILES.each { |f| FileUtils.cp("#{__dir__}/#{f}", PORT) }
  src.sub!("void mrb_fmrb_fft_init(mrb_state *mrb)\n{\n") { |m| m + CALL } or abort "binding changed"
else
  [PORT, MIRROR].each { |d| FILES.each { |f| FileUtils.rm_f("#{d}/#{f}") } }
end
File.write(BIND, src)
# the list of the files is made when CMake runs
FileUtils.touch("components/picoruby-esp32/CMakeLists.txt")
