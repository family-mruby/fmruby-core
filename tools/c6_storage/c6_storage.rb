# frozen_string_literal: true
#
# The storage image "with the C6 update" (doc/c6_update): the files of the
# plain one plus the firmware for the ESP32-C6 and its licences, under
# /usr/share/c6, where the machine looks for it (main/drivers/wifi/c6_file.h).
# rake c6:storage runs this; the container that has littlefs-python is its.
#
# The machine removes only the firmware when it is no longer needed. The three
# texts stay (about 70 KB).

require "digest"
require "fileutils"
require "json"
require "yaml"
require_relative "../kanji/sources" # fetch_pinned: a download checked by its SHA-256

module C6Storage
  PIN = File.expand_path("../../config/c6_firmware.yml", __dir__)
  DIR = "usr/share/c6"
  FIRMWARE = "#{DIR}/esp32c6-hosted.bin"
  # The notices of the parts of ESP-IDF in the firmware: whoever made it does not
  # ship them, and their licences ask for them beside a binary.
  NOTICES = File.expand_path("NOTICES.txt", __dir__)
  MIN_FREE = 1024 * 1024

  class Error < StandardError; end

  module_function

  def pin(path = PIN) = YAML.safe_load_file(path)

  # The two files of the pin, fetched into work/<version>/ unless they are
  # there already: { "firmware" => path, "license" => path }.
  def fetch(pin, work)
    dir = File.join(work, pin["version"])
    %w[firmware license].to_h do |k|
      path = File.join(dir, File.basename(pin[k]["url"]))
      begin
        KanjiSources.fetch_pinned(pin[k]["url"], path, pin[k]["sha256"])
      rescue StandardError => e
        raise Error, "the C6 #{k} could not be had: #{e.message}"
      end
      size = File.size(path)
      raise Error, "#{path}: #{size} bytes, expected #{pin[k]['size']}" unless size == pin[k]["size"]
      [k, path]
    end
  end

  # Only a P4 build that speaks esp-hosted 2.x and whose C6 may be on 1.x has
  # a use for it. options: build/fmrb_build_options.json.
  def refusal(options)
    hw = options["FMRB_HW_TARGET"]
    return nil if hw == "TAB5" || (hw == "NARYAv4" && options["FMRB_HOSTED2"] == "1")
    "build/ is a #{hw} build: the C6 update goes with TAB5, or NARYAv4 with FMRB_HOSTED2=1"
  end

  def source_text(pin)
    <<~TEXT
      esp32c6-hosted.bin: #{pin['name']}, version #{pin['version']}

      Made and distributed by: #{pin['project']}
      Taken unchanged from: #{pin['release']}
      (#{File.basename(pin['firmware']['url'])}, #{pin['firmware']['size']} bytes,
      SHA-256 #{pin['firmware']['sha256']})
      License: #{pin['license_name']}, the full text is in LICENSE beside this file.
      It is built from Espressif's ESP-Hosted and ESP-IDF, whose parts carry
      notices of their own: NOTICES.txt beside this file.

      Family mruby writes it to the wireless chip only when you ask for the
      update on the screen, and removes the .bin when it is no longer needed.
    TEXT
  end

  # A copy of the plain tree with the files added.
  def stage(plain, dest, pin, files)
    raise Error, "#{plain}/#{DIR} is there already" if File.exist?(File.join(plain, DIR))
    FileUtils.rm_rf(dest)
    FileUtils.cp_r(plain, dest, preserve: true)
    FileUtils.mkdir_p(File.join(dest, DIR))
    FileUtils.cp(files["firmware"], File.join(dest, FIRMWARE))
    FileUtils.cp(files["license"], File.join(dest, DIR, "LICENSE"))
    FileUtils.cp(NOTICES, File.join(dest, DIR, "NOTICES.txt"))
    File.write(File.join(dest, DIR, "SOURCE.txt"), source_text(pin))
  end

  def tree(dir)
    Dir.glob("**/*", File::FNM_DOTMATCH, base: dir).reject { |f| File.directory?(File.join(dir, f)) }
       .to_h { |f| [f, Digest::SHA256.file(File.join(dir, f)).hexdigest] }
  end

  # read: what read_image.py says of the image. Returns the free bytes.
  def check(read, staged, pin)
    want = tree(staged)
    got = read["files"]
    odd = (want.keys | got.keys).reject { |f| want[f] == got[f] }.sort
    raise Error, "the image does not hold what was put in: #{odd.first(5).join(', ')}" unless odd.empty?
    raise Error, "#{FIRMWARE} in the image is not the pinned file" unless got[FIRMWARE] == pin["firmware"]["sha256"]
    free = read["size"] - read["used"]
    if free < MIN_FREE
      raise Error, "only #{free} bytes of the storage would be free, at least #{MIN_FREE} wanted " \
                   "(this checkout's flash_local/ takes room too; a release has none)"
    end
    free
  end
end
