# build.rb <picture.png> <output.png> <source commit>
# One file that is a PNG and, named .html, a machine: the page is in a tEXt
# chunk, the machine's parts in a chunk of its own (fmRb), which the page reads
# as the text of a <plaintext> element, so it works from file:// too. After
# `rake edge:worker:build`; `rake edge:png` runs both.
require "zlib"
require "json"
ROOT = File.expand_path("../..", __dir__)
BUILD = ENV["FMRB_EDGE_BUILD_DIR"].to_s.empty? ? File.join(ROOT, "edge/build") : File.expand_path(ENV["FMRB_EDGE_BUILD_DIR"], ROOT)
rd = ->(n) { File.binread(File.join(ROOT, n)) }
built = ->(n) { File.binread(File.join(BUILD, n)) }

def leb(s, at)
  v = sh = 0
  loop { b = s.getbyte(at); at += 1; v |= (b & 127) << sh; sh += 7; return [v, at] if b < 128 }
end

# Without the function names, which only help to read a trap.
def without_names(wasm)
  out = wasm.byteslice(0, 8); at = 8
  while at < wasm.bytesize
    from = at; id = wasm.getbyte(at); size, body = leb(wasm, at + 1); at = body + size
    if id == 0
      n, s = leb(wasm, body)
      next if wasm.byteslice(s, n) == "name"
    end
    out << wasm.byteslice(from, at - from)
  end
  out
end

# Without the apps that are only there for tests.
def without_tests(pack)
  out = pack.byteslice(0, 8); at = 8
  while at < pack.bytesize
    n, s = pack.byteslice(at + 1, 8).unpack("VV")
    out << pack.byteslice(at, 9 + n + s) unless pack.byteslice(at + 9, n).start_with?("flash/app/test/")
    at += 9 + n + s
  end
  out
end

# What `require` takes without a file: the table of the build (picoruby-require),
# and what picoruby-cruby-compat adds to it when the first gem is loaded. For
# findNeeds() of edge/html/export.mjs; the page itself does not use it.
table = rd["components/picoruby-esp32/picoruby/build/family-mruby-edge/mrbgems/picogem_init.c"][/prebuilt_gems\[\] = \{(.*?)\};/m, 1]
features = table.to_s.scan(/"([^"]+)"/).flatten.uniq
abort "no names in picogem_init.c" if features.empty?
with_gems = Dir[File.join(ROOT, "lib/gems/picoruby-cruby-compat/mrblib/*.rb")].sort.flat_map { |f| File.read(f).scan(/\$LOADED_FEATURES << "([^"]+)"/).flatten }

core = built["worker/core.mjs"].sub("export default createFmrbEdge;", "").gsub("import.meta.url", "location.href")
image = rd["edge/host/image.mjs"].gsub(/^export /, "")
machine = rd["edge/host/machine.mjs"].gsub(/^import .*$/, "").gsub(/^export /, "")
sound = rd["edge/worker/src/sound.mjs"].gsub(/^export /, "") + rd["edge/worker/page/sound_worklet.mjs"].gsub(/^import .*$/, "")
page = ["const SOUND_WORKLET = #{JSON.generate(sound)};", core, image, machine, rd["tools/web/remote/keymap.js"].sub("'use strict';", ""), rd["edge/png/page.js"].sub("__COMMIT__", ARGV[2])].join("\n")

index = []
payload = "".b
{ "page.js" => page, "core.wasm" => without_names(built["worker/core.wasm"]),
  "flash.pack" => without_tests(built["flash.pack"]),
  "features.json" => JSON.generate(features: features, withGems: with_gems),
  "licenses" => %w[LICENSE THIRD_PARTY_LICENSES.md ASSETS.md].map { |f| rd[f] }.join("\n\n#{"=" * 78}\n\n") }.each do |name, data|
  z = Zlib::Deflate.new(9, -15, 9)
  packed = z.deflate(data, Zlib::FINISH).b
  packed = packed.gsub(/[\r=]/n) { |c| "=".b + (c.ord + 64).chr.b }
  index << [name, payload.bytesize, packed.bytesize]
  payload << packed
  puts "#{name}: #{data.bytesize} -> #{packed.bytesize}"
end
abort "CR in the payload" if payload.include?("\r")

chunk = ->(type, data) { [data.bytesize].pack("N") + type + data + [Zlib.crc32(type + data)].pack("N") }
png = File.binread(ARGV[0])
at = 8
image_chunks = []
while at < png.bytesize
  n, t = png.byteslice(at, 8).unpack("Na4")
  image_chunks << [t, png.byteslice(at + 8, n)] if %w[IHDR PLTE IDAT].include?(t)
  at += 12 + n
end
html = rd["edge/png/boot.html"].sub("__PARTS__", JSON.generate(index)).sub("__TOTAL__", payload.bytesize.to_s)
abort "NUL or CR in the page" if html =~ /[\0\r]/n
head = image_chunks.shift
rest = image_chunks.map { |t, d| chunk[t.b, d] }.join
abort "the picture's data would end the HTML comment" if rest =~ /--!?>/n
out = "\x89PNG\r\n\x1a\n".b + chunk["IHDR".b, head[1]] + chunk["tEXt".b, "Comment\0".b + html.b] + rest +
      chunk["tEXt".b, "Copyright\0GPL-3.0; the source is github.com/family-mruby/fmruby-core at #{ARGV[2]}".b] +
      chunk["fmRb".b, "--><plaintext>".b + payload] + chunk["IEND".b, "".b]
File.binwrite(ARGV[1], out)
puts "#{ARGV[1]}: #{out.bytesize} bytes"
