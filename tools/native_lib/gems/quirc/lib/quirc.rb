# Reads QR codes with quirc (https://github.com/dlbeer/quirc), whose machine
# code is in ../native.
#
#   require "quirc"
#   codes = Quirc.decode(gray, 320, 240)     # one byte a pixel, 0 is black
#   codes[0].text                            # => "https://..."
#   codes[0].corners                         # => [[x, y], ...], 4 of them, from
#                                            #    the code's top left, clockwise
module Quirc
  class Code
    attr_reader :text, :version, :corners

    def initialize(text, version, corners)
      @text = text
      @version = version
      @corners = corners
    end
  end

  NATIVE = "#{File.dirname(__dir__)}/native"

  # An Array of Quirc::Code, empty when there is none
  def self.decode(gray, width, height)
    raise ::ArgumentError, "width and height must be 1 or more" if width < 1 || height < 1
    if gray.bytesize != width * height
      raise ::ArgumentError, "#{width}x#{height} needs #{width * height} bytes, got #{gray.bytesize}"
    end
    @lib ||= ::NativeLib.open(NATIVE)
    begin
      bytes = @lib.call(:decode, gray, width, height)
    rescue ::NativeLib::Error => e
      raise unless e.message == "no memory"
      # Objects nobody uses may be in the way: a library's allocations do not
      # start the collector
      ::GC.start
      bytes = @lib.call(:decode, gray, width, height)
    end
    unpack(bytes)
  end

  # The records of quirc_gem.c
  def self.unpack(bytes)
    codes = []
    return codes unless bytes
    at = 0
    while at < bytes.bytesize
      size = u16(bytes, at + 2)
      corners = []
      i = 0
      while i < 4
        corners << [s16(bytes, at + 4 + i * 4), s16(bytes, at + 6 + i * 4)]
        i += 1
      end
      codes << Code.new(bytes.byteslice(at + 20, size), u16(bytes, at), corners)
      at += 20 + size
    end
    codes
  end

  def self.u16(bytes, at)
    bytes.getbyte(at) | (bytes.getbyte(at + 1) << 8)
  end

  def self.s16(bytes, at)
    v = u16(bytes, at)
    v < 32768 ? v : v - 65536
  end
end
