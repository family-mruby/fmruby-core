#!/usr/bin/env ruby
# Gray pictures (PGM, P5) with QR codes, for quirc:
#
#   ruby tools/native_lib/make_qr_images.rb --sample FILE   the sample of flash/app/test/qr_reader
#   ruby tools/native_lib/make_qr_images.rb DIR             what flash/app/test/native_lib_check reads
#
# Needs the gem rqrcode_core on the PC (gem install rqrcode_core).
require "fileutils"
require "rqrcode_core"

# Codes on a w x h sheet: [text, center x, center y, pixels a module, degrees].
# Not the clean two values of a drawing: a slope of light, noise, soft edges.
def picture(w, h, codes, seed: 1, plain: false)
  rnd = Random.new(seed)
  mats = codes.map do |text, cx, cy, size, deg|
    m = RQRCodeCore::QRCode.new([{ data: text.dup.force_encoding("BINARY"), mode: :byte_8bit }], level: :m).modules
    a = deg * Math::PI / 180
    [m, cx, cy, size.to_f, Math.cos(a), Math.sin(a), m.size]
  end
  light = lambda do |x, y|
    dark = mats.any? do |m, cx, cy, size, cos, sin, n|
      dx = x - cx
      dy = y - cy
      col = ((dx * cos + dy * sin) / size + n / 2.0).floor
      row = ((dy * cos - dx * sin) / size + n / 2.0).floor
      col.between?(0, n - 1) && row.between?(0, n - 1) && m[row][col]
    end
    dark ? 0 : 1
  end
  out = String.new(capacity: w * h, encoding: "BINARY")
  h.times do |y|
    w.times do |x|
      if plain
        out << (light.(x + 0.5, y + 0.5) == 1 ? 255 : 0)
      else
        v = [0.25, 0.75].sum { |sy| [0.25, 0.75].sum { |sx| light.(x + sx, y + sy) } } / 4.0
        out << (40 + 160 * v + 30 * x / w + rnd.rand(-8..8)).round.clamp(0, 255)
      end
    end
  end
  "P5\n#{w} #{h}\n255\n".b + out
end

JA = "日本語のQRコード: 家族のRuby"
if ARGV[0] == "--sample"
  File.binwrite(ARGV[1], picture(200, 100, [["Family mruby", 49, 50, 3, 0], ["こんにちは", 148, 50, 3, 0]], plain: true))
elsif ARGV[0]
  dir = ARGV[0]
  FileUtils.mkdir_p(dir)
  { "one_320" => [320, 240, [["https://example.com/family-mruby", 160, 120, 5, 12]]],
    "ja_320" => [320, 240, [[JA, 160, 120, 5, 0]]],
    "two_320" => [320, 240, [["first", 80, 110, 6, 0], ["second", 238, 130, 5, 20]]],
    "none_320" => [320, 240, []],
    "one_640" => [640, 480, [["https://example.com/family-mruby", 320, 240, 9, 12]]],
    "two_640" => [640, 480, [["first", 170, 230, 9, 0], [JA, 460, 250, 7, 20]]]
  }.each { |name, (w, h, codes)| File.binwrite("#{dir}/#{name}.pgm", picture(w, h, codes)) }
else
  abort "usage: make_qr_images.rb DIR | --sample FILE"
end
