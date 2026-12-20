# Core methods CRuby has and the mruby VM does not (or not with these
# arguments). Each is defined only where missing.

class << Encoding
  def default_external = (@default_external ||= Encoding::UTF_8) unless Encoding.respond_to?(:default_external)
  def default_internal = @default_internal unless Encoding.respond_to?(:default_internal)

  unless Encoding.respond_to?(:default_external=)
    def default_external=(enc)
      @default_external = enc
    end
  end

  unless Encoding.respond_to?(:default_internal=)
    def default_internal=(enc)
      @default_internal = enc
    end
  end
end

class String
  # each_line(chomp: true): the separator taken off each line
  alias_method :__compat_each_line, :each_line

  def each_line(separator = "\n", chomp: false, &block)
    return to_enum(:each_line, separator, chomp: chomp) unless block
    return __compat_each_line(separator, &block) unless chomp

    __compat_each_line(separator) do |line|
      block.call(separator == "\n" ? line.chomp : line.delete_suffix(separator))
    end
    self
  end

  def lines(separator = "\n", chomp: false)
    out = []
    each_line(separator, chomp: chomp) { |l| out << l }
    out
  end
end

class IO
  def set_encoding(*) = self unless method_defined?(:set_encoding)
end

module Kernel
  # load(path, module): the file's top-level methods become private methods
  # of the module and its constants the module's, as CRuby's wrap does
  alias_method :__compat_load, :load

  def load(path, wrap = false)
    return __compat_load(path) unless wrap.is_a?(Module)

    before = wrap.instance_methods(false)
    wrap.module_eval(File.read(path), path)
    added = wrap.instance_methods(false) - before
    wrap.send(:private, *added) unless added.empty?
    true
  end
end

module Process
  CLOCK_REALTIME = 0 unless const_defined?(:CLOCK_REALTIME)
  CLOCK_MONOTONIC = 1 unless const_defined?(:CLOCK_MONOTONIC)
  CLOCK_PROCESS_CPUTIME_ID = 2 unless const_defined?(:CLOCK_PROCESS_CPUTIME_ID)

  unless respond_to?(:clock_gettime)
    def self.clock_gettime(id, unit = :float_second)
      t = __clock(id)
      case unit
      when :float_second then t
      when :float_millisecond then t * 1000.0
      when :float_microsecond then t * 1_000_000.0
      when :second then t.to_i
      when :millisecond then (t * 1000).to_i
      when :microsecond then (t * 1_000_000).to_i
      when :nanosecond then (t * 1_000_000_000).to_i
      else raise ArgumentError, "unexpected unit: #{unit}"
      end
    end
  end
end

class Module
  # ruby2_keywords: this VM passes keywords as CRuby 3 does, so marking a
  # method changes nothing (delegate.rb and rack call it)
  unless private_method_defined?(:ruby2_keywords) || method_defined?(:ruby2_keywords)
    def ruby2_keywords(*) = nil
    private :ruby2_keywords
  end
end

class Proc
  def ruby2_keywords = self unless method_defined?(:ruby2_keywords)
end

class Array
  # CRuby's Array answers to_ary with itself; without it respond_to?(:to_ary)
  # is false and code that looks for it (rack's ContentLength and ETag) takes
  # an Array body for something else, silently
  def to_ary = self unless method_defined?(:to_ary)
end

class Regexp
  # the option bits of CRuby's Regexp.new (taken and not acted on here)
  FIXEDENCODING = 16 unless const_defined?(:FIXEDENCODING)
  NOENCODING = 32 unless const_defined?(:NOENCODING)
end

# Encoding is this VM's stand-in (the constants are their names, as frozen
# Strings): the names CRuby's Encoding looks up, its errors, and what an
# encoding is asked (dummy?).
class EncodingError < StandardError; end unless Object.const_defined?(:EncodingError)

module Encoding
  class CompatibilityError < EncodingError; end unless const_defined?(:CompatibilityError)
  class UndefinedConversionError < EncodingError; end unless const_defined?(:UndefinedConversionError)
  class InvalidByteSequenceError < EncodingError; end unless const_defined?(:InvalidByteSequenceError)
  class ConverterNotFoundError < EncodingError; end unless const_defined?(:ConverterNotFoundError)
  # a dummy encoding CRuby has (rack names it); strings are never in it here
  ISO_2022_JP = "ISO-2022-JP".freeze unless const_defined?(:ISO_2022_JP)
end

class << Encoding
  unless Encoding.respond_to?(:name_list)
    def name_list = %w[ASCII-8BIT UTF-8 US-ASCII ISO-2022-JP BINARY ASCII locale external filesystem]
  end

  unless Encoding.respond_to?(:find)
    # Encoding.find("utf-8") -> Encoding::UTF_8; ArgumentError for a name it does not know
    def find(name)
      n = name.to_s
      return name if name.is_a?(String) && [Encoding::UTF_8, Encoding::BINARY, Encoding::US_ASCII, Encoding::ISO_2022_JP].any? { |e| e.equal?(name) }

      case n.downcase
      when "utf-8", "utf8", "cp65001" then Encoding::UTF_8
      when "ascii-8bit", "binary" then Encoding::BINARY
      when "us-ascii", "ascii", "ansi_x3.4-1968", "646" then Encoding::US_ASCII
      when "iso-2022-jp" then Encoding::ISO_2022_JP
      when "locale", "external", "filesystem" then default_external
      when "internal" then default_internal
      else raise ArgumentError, "unknown encoding name - #{n}"
      end
    end
  end
end

class String
  # an encoding here is a String (its name): ISO-2022-JP is CRuby's dummy one
  def dummy? = equal?(Encoding::ISO_2022_JP) unless method_defined?(:dummy?)

  # Encoding#name and #names of such an encoding (WEBrick names the
  # filesystem's in a charset). Another String raises NoMethodError as in
  # CRuby, but answers respond_to?(:name) with true, unlike CRuby.
  unless method_defined?(:name)
    def name
      unless [Encoding::UTF_8, Encoding::BINARY, Encoding::US_ASCII, Encoding::ISO_2022_JP].any? { |e| e.equal?(self) }
        raise NoMethodError, "undefined method 'name' for an instance of String"
      end

      self
    end

    def names = [name]
  end
end

class Time
  # "Sun, 06 Nov 1994 08:49:37 GMT" (require "time"): the time in UTC, self unchanged
  unless method_defined?(:httpdate)
    def httpdate = getutc.strftime("%a, %d %b %Y %H:%M:%S GMT")
  end

  unless respond_to?(:httpdate)
    # the three forms of RFC 2616 3.3.1 (IMF-fixdate, RFC 850, asctime)
    def self.httpdate(str)
      s = str.to_s
      if (m = /\A\s*(?:Sun|Mon|Tue|Wed|Thu|Fri|Sat), (\d{2}) (Jan|Feb|Mar|Apr|May|Jun|Jul|Aug|Sep|Oct|Nov|Dec) (\d{4}) (\d{2}):(\d{2}):(\d{2}) GMT\s*\z/.match(s))
        d, mon, y, h, mi, se = m[1], m[2], m[3], m[4], m[5], m[6]
      elsif (m = /\A\s*(?:Sunday|Monday|Tuesday|Wednesday|Thursday|Friday|Saturday), (\d{2})-(Jan|Feb|Mar|Apr|May|Jun|Jul|Aug|Sep|Oct|Nov|Dec)-(\d{2}) (\d{2}):(\d{2}):(\d{2}) GMT\s*\z/.match(s))
        d, mon, y, h, mi, se = m[1], m[2], m[3], m[4], m[5], m[6]
        y = (y.to_i < 50 ? 2000 : 1900) + y.to_i
      elsif (m = /\A\s*(?:Sun|Mon|Tue|Wed|Thu|Fri|Sat) (Jan|Feb|Mar|Apr|May|Jun|Jul|Aug|Sep|Oct|Nov|Dec) ( \d|\d{2}) (\d{2}):(\d{2}):(\d{2}) (\d{4})\s*\z/.match(s))
        mon, d, h, mi, se, y = m[1], m[2], m[3], m[4], m[5], m[6]
      else
        raise ArgumentError, "not RFC 2616 compliant date: #{s.inspect}"
      end
      Time.gm(y.to_i, "JanFebMarAprMayJunJulAugSepOctNovDec".index(mon) / 3 + 1, d.to_i, h.to_i, mi.to_i, se.to_i)
    end
  end
end
