# require "ipaddr" on a VM whose Integer has no big numbers (the boards':
# no mruby-bigint): Ruby's ipaddr.rb keeps an IPv6 address in one 128-bit
# Integer and cannot load there. This IPAddr keeps the address as its bytes
# and has what rack-protection and Sinatra ask of it (new with a prefix,
# include?, ===, ipv4?, ipv6?, to_s, prefix, ==). On a VM with big numbers
# (fmruby-web's) nothing here is defined and ipaddr.rb is the one loaded.
module CRubyCompat
  def self.bigint?
    (2**70).is_a?(Integer) && (2**70) > (2**69)
  rescue StandardError
    false
  end
end

if !CRubyCompat.bigint? && !Object.const_defined?(:IPAddr)
  class IPAddr
    class Error < ArgumentError; end
    class InvalidAddressError < Error; end
    class AddressFamilyError < Error; end
    class InvalidPrefixError < InvalidAddressError; end

    attr_reader :family, :prefix

    def initialize(addr = "::", family = nil)
      s = addr.to_s
      plen = nil
      if (i = s.index("/"))
        plen = s[(i + 1)..]
        s = s[0, i]
      end
      s = s[1..-2] if s.start_with?("[") && s.end_with?("]")
      bytes = IPAddr.__v4(s)
      if bytes
        @family = 2
      else
        bytes = IPAddr.__v6(s) or raise InvalidAddressError, "invalid address: #{addr}"
        @family = 10
      end
      bits = bytes.size * 8
      if plen.nil?
        @prefix = bits
      else
        raise InvalidPrefixError, "invalid length: #{addr}" unless !plen.empty? && plen.bytes.all? { |b| b >= 48 && b <= 57 }
        @prefix = plen.to_i
        raise InvalidPrefixError, "invalid length: #{addr}" if @prefix > bits
      end
      @bytes = IPAddr.__mask(bytes, @prefix)
    end

    def self.__v4(s)
      parts = s.split(".", -1)
      return nil unless parts.size == 4
      out = []
      parts.each do |p|
        return nil if p.empty? || p.size > 3 || !p.bytes.all? { |b| b >= 48 && b <= 57 }
        n = p.to_i
        return nil if n > 255
        out << n
      end
      out
    end

    def self.__hex16(p)
      return nil if p.empty? || p.size > 4
      p.downcase.bytes.each { |b| return nil unless (b >= 48 && b <= 57) || (b >= 97 && b <= 102) }
      p.to_i(16)
    end

    def self.__v6(s)
      return nil unless s.include?(":")
      head, tail = s.include?("::") ? s.split("::", 2) : [s, nil]
      return nil if tail && tail.include?("::")
      words = lambda do |part|
        return [] if part.nil? || part.empty?
        ws = []
        ps = part.split(":", -1)
        ps.each_with_index do |p, i|
          if i == ps.size - 1 && p.include?(".")
            v4 = __v4(p) or return nil
            ws << (v4[0] << 8 | v4[1]) << (v4[2] << 8 | v4[3])
          else
            w = __hex16(p) or return nil
            ws << w
          end
        end
        ws
      end
      h = words.call(head) or return nil
      t = words.call(tail) or return nil
      if tail
        return nil if h.size + t.size > 7
        all = h + [0] * (8 - h.size - t.size) + t
      else
        return nil unless h.size == 8
        all = h
      end
      all.flat_map { |w| [w >> 8, w & 255] }
    end

    def self.__mask(bytes, prefix)
      out = []
      bytes.each_with_index do |b, i|
        left = prefix - i * 8
        out << if left >= 8 then b
               elsif left <= 0 then 0
               else b & (0xff << (8 - left)) & 0xff
               end
      end
      out
    end

    def ipv4? = @family == 2
    def ipv6? = @family == 10
    def hton = @bytes.pack("C*")
    def __bytes = @bytes

    def include?(other)
      other = IPAddr.new(other.to_s) unless other.is_a?(IPAddr)
      return false unless other.family == @family
      IPAddr.__mask(other.__bytes, @prefix) == @bytes
    end
    alias === include?

    def ==(other)
      unless other.is_a?(IPAddr)
        begin
          other = IPAddr.new(other.to_s)
        rescue InvalidAddressError
          return false
        end
      end
      other.family == @family && other.__bytes == @bytes
    end
    alias eql? ==

    def hash = [@family, @bytes].hash

    def to_s
      return @bytes.join(".") if ipv4?
      ws = (0...8).map { |i| @bytes[i * 2] << 8 | @bytes[i * 2 + 1] }
      # the longest run of zero words (two or more) becomes ::
      best = nil
      i = 0
      while i < 8
        if ws[i] == 0
          j = i
          j += 1 while j < 8 && ws[j] == 0
          best = [i, j - i] if j - i > 1 && (best.nil? || j - i > best[1])
          i = j
        else
          i += 1
        end
      end
      hex = ws.map { |w| w.to_s(16) }
      return hex.join(":") unless best
      (hex[0, best[0]].join(":") + "::" + hex[(best[0] + best[1])..].join(":"))
    end
    def to_string = to_s

    def inspect = "#<IPAddr: #{ipv4? ? 'IPv4' : 'IPv6'}:#{self}/#{@prefix}>"
  end
  $LOADED_FEATURES << "ipaddr" unless $LOADED_FEATURES.include?("ipaddr")
end
