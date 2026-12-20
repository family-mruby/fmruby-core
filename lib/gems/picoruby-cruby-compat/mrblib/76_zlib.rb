# require "zlib" on a VM without zlib (the boards'): the name only, so that a
# library that loads it for an option it may not use (rack-session's cookie
# coders) loads. Each method raises NotImplementedError. On a VM with
# picoruby-zlib (fmruby-web's) nothing here is defined.
unless Object.const_defined?(:Zlib)
  module Zlib
    class Error < StandardError; end
    class DataError < Error; end
    class BufError < Error; end

    def self.__missing(what)
      raise NotImplementedError, "Zlib.#{what}: this VM has no zlib"
    end

    def self.deflate(*) = __missing("deflate")
    def self.inflate(*) = __missing("inflate")
    def self.crc32(*) = __missing("crc32")
    def self.adler32(*) = __missing("adler32")
    def self.gzip(*) = __missing("gzip")
    def self.gunzip(*) = __missing("gunzip")

    class Deflate
      def self.deflate(*) = Zlib.__missing("Deflate.deflate")
      def initialize(*) = Zlib.__missing("Deflate.new")
    end

    class Inflate
      def self.inflate(*) = Zlib.__missing("Inflate.inflate")
      def initialize(*) = Zlib.__missing("Inflate.new")
    end
  end
  $LOADED_FEATURES << "zlib" unless $LOADED_FEATURES.include?("zlib")
end
