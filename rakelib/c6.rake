# rakelib/c6.rake
# The second storage image of a P4 build, with the firmware for its wireless
# chip (ESP32-C6) in it (doc/c6_update, doc/reference/c6_update.md).
#
#   rake build:esp32    # TAB5, or NARYAv4 with FMRB_HOSTED2=1
#   rake c6:storage     # build/storage_c6.bin beside build/storage.bin
#
# It works on a copy of build/storage_root: the plain image and its tree stay
# as the build left them. Everything but the storage is the same firmware, so
# the installer stages this one file more (.github/workflows/
# release-installer.yml of the parent repository looks for this rakefile).
require_relative "../tools/c6_storage/c6_storage"

C6_STORAGE_ROOT = "build/storage_c6_root"
C6_STORAGE_IMAGE = "build/storage_c6.bin"

namespace :c6 do
  desc "Storage image with the C6 update in it (build/storage_c6.bin) from the finished P4 build in build/ (C6_PIN=<yml> for another pin file)"
  task :storage do
    require "json"
    %W[#{FLASH_KEEP_ROOT} build/storage.bin build/flasher_args.json build/#{FmrbBuildOptions::FILE}].each do |f|
      abort "c6:storage: no #{f}: rake build:esp32 first" unless File.exist?(f)
    end
    rm_f C6_STORAGE_IMAGE, verbose: false
    begin
      no = C6Storage.refusal(JSON.parse(File.read("build/#{FmrbBuildOptions::FILE}"))) and raise C6Storage::Error, no
      pin = C6Storage.pin(ENV["C6_PIN"] || C6Storage::PIN)
      files = C6Storage.fetch(pin, "tmp/c6_firmware")
      C6Storage.stage(FLASH_KEEP_ROOT, C6_STORAGE_ROOT, pin, files)

      # As components/esp_littlefs makes the plain one: the same tool, the
      # partition's size (the plain image's), names as long, 4 KB blocks.
      name_max = File.read("sdkconfig")[/^CONFIG_LITTLEFS_OBJ_NAME_LEN=(\d+)/, 1] or
        raise C6Storage::Error, "sdkconfig has no CONFIG_LITTLEFS_OBJ_NAME_LEN"
      venv = "/project/build/littlefs_py_venv/bin"
      part = "#{C6_STORAGE_IMAGE}.part"
      sh "#{DOCKER_CMD} #{venv}/littlefs-python create /project/#{C6_STORAGE_ROOT} /project/#{part} " \
         "--fs-size=#{File.size('build/storage.bin')} --name-max=#{name_max} --block-size=4096", verbose: false
      out = `#{DOCKER_CMD} #{venv}/python /project/tools/c6_storage/read_image.py /project/#{part} #{name_max}`
      raise C6Storage::Error, "the image could not be read back" unless $?.success?
      read = JSON.parse(out[/^\{.*\}\s*\z/m])
      free = C6Storage.check(read, C6_STORAGE_ROOT, pin)
      mv part, C6_STORAGE_IMAGE, verbose: false
    rescue C6Storage::Error => e
      rm_f part, verbose: false if part
      abort "c6:storage: #{e.message}"
    end
    offset = JSON.parse(File.read("build/flasher_args.json")).dig("storage", "offset")
    puts "c6:storage: #{C6_STORAGE_IMAGE}, #{read['size']} bytes, #{read['files'].size} files, " \
         "#{free} bytes free; written at #{offset} in place of storage.bin (/home is erased)"
    puts "c6:storage: /#{C6Storage::FIRMWARE} #{pin['version']}, SHA-256 #{read['files'][C6Storage::FIRMWARE]}"
  end
end
