class Camera
  # The current picture as a 24-bit BMP. The file is written through File, so
  # the app's file rules hold for it as for any other.
  def save(path)
    w = width
    h = height
    row = (w * 3 + 3) / 4 * 4
    File.open(path, "wb") do |f|
      # A picture first: with none, _bmp_rows raises before anything is written
      n = 8192 / row
      n = 1 if n < 1
      n = h if n > h
      rows = _bmp_rows(0, n)
      f.write(_bmp_header(w, h, row * h))
      y = 0
      while true
        f.write(rows)
        y += n
        break if y >= h
        n = h - y if n > h - y
        rows = _bmp_rows(y, n)
      end
    end
    path
  end

  private

  # 4-byte fields, least byte first: "BM" and the size of the file, where the
  # pixels start, the size of the second header, width, height, 1 plane of 24
  # bits, no compression, the pixels' bytes, 72 dots an inch
  def _bmp_header(w, h, size)
    s = "\0" * 54
    s.setbyte(0, 0x42)
    s.setbyte(1, 0x4D)
    fields = [size + 54, 0, 54, 40, w, h, 1 | 24 << 16, 0, size, 2835, 2835]
    at = 2
    fields.each do |v|
      4.times do |i|
        s.setbyte(at + i, v >> i * 8 & 255)
      end
      at += 4
    end
    s
  end
end
