# rakelib/native_lib.rake
# C libraries that are added after the firmware (doc/native_lib/plan.md):
# tools/native_lib makes them, components/fmrb_nlib loads them.

namespace :native_lib do
  desc "The tool that makes .fnl files and the loader that reads them (host gcc, ASan, no docker)"
  task :test do
    sh "ruby test/native_lib/run.rb"
  end

  desc "Make a gem with a C library in tmp/native_lib/gems (GEM=tools/native_lib/gems/quirc; docker for the ESP32s, network)"
  task :gem do
    sh({ "NLIB_IMAGE" => IMAGE }, "ruby tools/native_lib/build_gem.rb #{ENV["GEM"] || "tools/native_lib/gems/quirc"}")
  end
end
