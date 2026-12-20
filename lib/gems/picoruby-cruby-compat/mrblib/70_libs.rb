# Parts of CRuby's core and of libraries written in C there (rubygems,
# rbconfig, openssl, socket, etc, timeout) that pure-Ruby libraries ask for
# when they are read (webrick, sinatra, un.rb): their names and the answers
# that make sense in a VM without processes, sockets or threads. Each is
# defined only where the VM does not have it.

# Helpers of this gem itself (not CRuby's)
module CRubyCompat
  # The blocks given to at_exit, last first, as CRuby runs them when the
  # program ends. This VM never ends a program on its own: whoever runs one
  # (web/ruby/lib/fmrb_web/program.rb) calls this at its end.
  def self.run_at_exit
    while (b = AT_EXIT.pop)
      b.call
    end
  end

  AT_EXIT = []
end

module Kernel
  unless private_method_defined?(:at_exit) || method_defined?(:at_exit)
    def at_exit(&block)
      raise ArgumentError, "called without a block" unless block

      CRubyCompat::AT_EXIT << block
      block
    end
    private :at_exit
  end
end

# ($0 is set in src/compat.c: a "$0" in this file would put the whole file's
# symbol table in writable memory, internal RAM on ESP32)
# ARGV of a VM given no command line (the boards' apps): empty
ARGV = [] unless Object.const_defined?(:ARGV)

class String
  unless method_defined?(:encode)
    # encode(dst = Encoding.default_internal, src = encoding, invalid:,
    # undef:, replace:) between the encodings this VM knows (UTF-8,
    # ASCII-8BIT, US-ASCII). The bytes stay as they are where both sides
    # agree; a byte or character the target cannot hold raises
    # Encoding::UndefinedConversionError, or becomes replace (U+FFFD for
    # UTF-8, "?" otherwise) with undef: :replace. invalid: :replace scrubs
    # invalid UTF-8. Other encodings: Encoding::ConverterNotFoundError.
    def encode(dst = nil, src = nil, **opts)
      if dst.is_a?(Hash)
        opts = dst
        dst = nil
      end
      dst ||= Encoding.default_internal
      return dup if dst.nil? && opts.empty?

      to = Encoding.find(dst || encoding)
      from = src ? Encoding.find(src) : encoding
      known = [Encoding::UTF_8, Encoding::BINARY, Encoding::US_ASCII]
      unless known.include?(to) && known.include?(from)
        raise Encoding::ConverterNotFoundError, "code converter not found (#{from} to #{to})"
      end

      utf8_out = to == Encoding::UTF_8
      rep = opts[:replace] || (utf8_out ? "\uFFFD" : "?")
      s = dup.force_encoding(from)
      if from == Encoding::UTF_8 && !s.valid_encoding?
        raise Encoding::InvalidByteSequenceError, "invalid byte sequence in UTF-8" unless opts[:invalid] == :replace

        s = s.scrub(rep)
      end
      if from != to && !(from == Encoding::US_ASCII && to != Encoding::US_ASCII)
        # leaving UTF-8 or ASCII-8BIT for another: only ASCII carries over
        bad = false
        out = String.new
        if from == Encoding::UTF_8
          s.each_char { |c| c.bytesize == 1 ? out << c : (bad = true; out << rep) }
        else
          s.each_byte { |b| b < 128 ? out << b.chr : (bad = true; out << rep) }
        end
        if bad && opts[:undef] != :replace && !(from == Encoding::BINARY && to == Encoding::BINARY)
          raise Encoding::UndefinedConversionError, "#{from == Encoding::UTF_8 ? 'U+' : '\\x'}... from #{from} to #{to}"
        end

        s = out
      end
      s.force_encoding(to)
    end
  end

  def encode!(*args, **opts) = replace(encode(*args, **opts)) unless method_defined?(:encode!)
end

class << File
  # fnmatch(pattern, path): what answers to_str is taken as its String, as
  # CRuby's implicit conversion does (the VM's C wants a String)
  alias_method :__compat_fnmatch, :fnmatch

  def fnmatch(pattern, path, flags = 0)
    pattern = pattern.to_str if !pattern.is_a?(String) && pattern.respond_to?(:to_str)
    path = path.to_str if !path.is_a?(String) && path.respond_to?(:to_str)
    __compat_fnmatch(pattern, path, flags)
  end

  def fnmatch?(pattern, path, flags = 0) = fnmatch(pattern, path, flags)
end

unless File.respond_to?(:stat)
  class File
    # File.stat(path): what the VM's File tells of a path. Without inodes and
    # owners here: ino, dev, uid and gid are 0, the mode is 0644 for a file
    # and 0755 for a directory.
    class Stat
      include Comparable

      attr_reader :size, :mtime, :atime, :ctime

      def initialize(path)
        path = path.to_path if path.respond_to?(:to_path)
        raise Errno::ENOENT, "rb_file_s_stat - #{path}" unless File.exist?(path)

        @directory = File.directory?(path)
        @mtime = File.mtime(path)
        @atime = File.respond_to?(:atime) ? File.atime(path) : @mtime
        @ctime = File.respond_to?(:ctime) ? File.ctime(path) : @mtime
        @size = @directory ? 0 : File.size(path)
      end

      def directory? = @directory
      def file? = !@directory
      def symlink? = false
      def pipe? = false
      def socket? = false
      def chardev? = false
      def blockdev? = false
      def ftype = @directory ? "directory" : "file"
      def zero? = @size.zero?
      def size? = @size.zero? ? nil : @size
      def mode = @directory ? 0o40755 : 0o100644
      def ino = 0
      def dev = 0
      def nlink = 1
      def uid = 0
      def gid = 0
      def readable? = true
      def writable? = true
      def executable? = @directory
      def <=>(other) = mtime <=> other.mtime
    end

    def self.stat(path) = Stat.new(path)
    def self.lstat(path) = Stat.new(path)
  end
end

class IO
  # readpartial(maxlen): what read gives, EOFError at the end
  unless method_defined?(:readpartial)
    def readpartial(maxlen, outbuf = nil)
      s = read(maxlen)
      raise EOFError, "end of file reached" if s.nil? || s.empty?

      outbuf ? outbuf.replace(s) : s
    end
  end

  # IO.copy_stream(src, dst, copy_length = nil, src_offset = nil): src and
  # dst an IO, a StringIO or a path; the bytes copied
  unless respond_to?(:copy_stream)
    def self.copy_stream(src, dst, copy_length = nil, src_offset = nil)
      close_src = close_dst = false
      if src.is_a?(String)
        src = File.open(src, "rb")
        close_src = true
      end
      if dst.is_a?(String)
        dst = File.open(dst, "wb")
        close_dst = true
      end
      src.seek(src_offset) if src_offset
      data = (copy_length ? src.read(copy_length) : src.read).to_s
      dst.write(data)
      data.bytesize
    ensure
      src.close if close_src
      dst.close if close_dst
    end
  end
end

# require "rubygems": Gem::Version (as rubygems compares versions) and the
# little of Gem a library asks when no gems are loaded through rubygems
unless Object.const_defined?(:Gem)
  module Gem
    VERSION = "3.6.0"

    class Version
      include Comparable

      PATTERN = /\A\s*([0-9]+(?:\.[0-9a-zA-Z]+)*(-[0-9A-Za-z-]+(\.[0-9A-Za-z-]+)*)?)?\s*\z/

      def self.correct?(version) = !version.nil? && PATTERN.match?(version.to_s)

      def self.create(input)
        return input if input.is_a?(Version)
        return nil if input.nil?

        new(input)
      end

      def initialize(version)
        raise ArgumentError, "Malformed version number string #{version}" unless self.class.correct?(version)

        v = version.to_s.strip
        v = "0" if v.empty?
        @version = v.gsub("-", ".pre.")
      end

      def version = @version
      alias to_s version
      def inspect = "#<Gem::Version #{@version.inspect}>"
      def hash = canonical_segments.hash
      def eql?(other) = other.is_a?(Version) && @version == other.version
      def prerelease? = @version.match?(/[a-zA-Z]/)

      def segments = @version.scan(/[0-9]+|[a-z]+/i).map { |s| s.match?(/\A\d+\z/) ? s.to_i : s }

      # the numbers before a letter and those after, trailing zeros taken off each
      def canonical_segments
        segs = segments
        i = segs.index { |s| s.is_a?(String) } || segs.size
        [segs[0, i], segs[i..] || []].map do |part|
          part = part.dup
          part.pop while !part.empty? && part.last == 0
          part
        end.reduce(:+)
      end

      def release = prerelease? ? Version.new(segments.take_while { |s| !s.is_a?(String) }.join(".")) : self

      def <=>(other)
        other = Version.new(other) if other.is_a?(String) && Version.correct?(other)
        return nil unless other.is_a?(Version)
        return 0 if @version == other.version

        lhs = canonical_segments
        rhs = other.canonical_segments
        limit = [lhs.size, rhs.size].max
        limit.times do |i|
          a = lhs[i] || 0
          b = rhs[i] || 0
          next if a == b
          return -1 if a.is_a?(String) && b.is_a?(Numeric)
          return 1 if a.is_a?(Numeric) && b.is_a?(String)

          return a <=> b
        end
        0
      end
    end

    # where a site puts the upstream gems (web/site.rb: /gems/NAME/lib)
    def self.dir = "/gems"
    def self.path = [dir]
    def self.loaded_specs = (@loaded_specs ||= {})
    def self.win_platform? = false
    def self.ruby_version = Version.new(RUBY_VERSION)
  end
end

# require "rbconfig": the keys libraries read to name the interpreter and
# the platform
unless Object.const_defined?(:RbConfig)
  module RbConfig
    major, minor, teeny = RUBY_VERSION.split(".")
    CONFIG = {
      "MAJOR" => major.to_s, "MINOR" => minor.to_s, "TEENY" => teeny.to_s, "PATCHLEVEL" => "0",
      "ruby_version" => "#{major}.#{minor}.0", "RUBY_PROGRAM_VERSION" => RUBY_VERSION,
      "ruby_install_name" => "ruby", "RUBY_INSTALL_NAME" => "ruby", "RUBY_BASE_NAME" => "ruby",
      "EXEEXT" => "", "DLEXT" => "so", "bindir" => "/usr/bin", "prefix" => "/usr",
      "host_os" => (Object.const_defined?(:RUBY_PLATFORM) && RUBY_PLATFORM.to_s.include?("wasm") ? "emscripten" : "linux"),
      "arch" => (Object.const_defined?(:RUBY_PLATFORM) ? RUBY_PLATFORM.to_s : "unknown")
    }
    def self.ruby = File.join(CONFIG["bindir"], CONFIG["ruby_install_name"] + CONFIG["EXEEXT"])
  end
end

# require "openssl": HMAC and Digest by the names OpenSSL gives them, over
# the VM's Digest (MD5, SHA1, SHA256, SHA384, SHA512). No ciphers here:
# OpenSSL::Cipher.new raises CipherError, as CRuby's does for an algorithm
# it lacks.
unless Object.const_defined?(:OpenSSL)
  module OpenSSL
    class OpenSSLError < StandardError; end

    class Digest
      # name => [the VM's class, block length]
      ALGORITHMS = { "MD5" => [:MD5, 64], "SHA1" => [:SHA1, 64], "SHA256" => [:SHA256, 64],
                     "SHA384" => [:SHA384, 128], "SHA512" => [:SHA512, 128] }.freeze

      class DigestError < OpenSSLError; end

      attr_reader :name

      def self.digest(name, data) = new(name).update(data).digest
      def self.hexdigest(name, data) = new(name).update(data).hexdigest

      def initialize(name = nil, data = nil)
        name ||= self.class.name.to_s.split("::").last
        n = name.is_a?(Digest) ? name.name : name.to_s.upcase.delete("-")
        raise RuntimeError, "Unsupported digest algorithm (#{name})." unless ALGORITHMS.key?(n)

        @name = n
        reset
        update(data) if data
      end

      def reset
        @buf = String.new
        self
      end

      def update(data)
        @buf << data.to_s.b
        self
      end
      alias << update

      def digest = ::Digest.const_get(ALGORITHMS[@name][0]).digest(@buf)
      def hexdigest = digest.unpack1("H*")
      def digest_length = digest.bytesize
      def block_length = ALGORITHMS[@name][1]

      ALGORITHMS.each_key do |n|
        const_set(n, Class.new(self) { define_method(:initialize) { |data = nil| super(n, data) } })
      end
    end

    # HMAC of RFC 2104 over the digest given (its name, an OpenSSL::Digest
    # or one of its classes)
    class HMAC
      def self.digest(digest, key, data) = new(key, digest).update(data).digest
      def self.hexdigest(digest, key, data) = new(key, digest).update(data).hexdigest

      def self.base64digest(digest, key, data)
        require "base64"
        Base64.strict_encode64(digest(digest, key, data))
      end

      def initialize(key, digest)
        @digest = digest.is_a?(Class) ? digest.new : Digest.new(digest.is_a?(Digest) ? digest.name : digest)
        key = key.to_s.b
        block = @digest.block_length
        key = Digest.new(@digest.name).update(key).digest if key.bytesize > block
        key = key + ("\0" * (block - key.bytesize))
        @ipad = String.new
        @opad = String.new
        key.each_byte do |b|
          @ipad << (b ^ 0x36).chr
          @opad << (b ^ 0x5c).chr
        end
        reset
      end

      def reset
        @data = String.new
        self
      end

      def update(data)
        @data << data.to_s.b
        self
      end
      alias << update

      def digest
        inner = Digest.new(@digest.name).update(@ipad).update(@data).digest
        Digest.new(@digest.name).update(@opad).update(inner).digest
      end

      def hexdigest = digest.unpack1("H*")
      alias to_s hexdigest
      alias inspect hexdigest
    end

    class Cipher
      class CipherError < OpenSSLError; end

      def self.ciphers = []

      def initialize(name)
        raise CipherError, "unsupported cipher algorithm: #{name}"
      end
    end

    module Random
      def self.random_bytes(n) = SecureRandom.random_bytes(n)
    end

    def self.fixed_length_secure_compare(a, b)
      raise ArgumentError, "inputs must be of equal length" unless a.bytesize == b.bytesize

      r = 0
      a.bytesize.times { |i| r |= a.getbyte(i) ^ b.getbyte(i) }
      r.zero?
    end

    def self.secure_compare(a, b)
      ha = Digest.digest("SHA256", a)
      hb = Digest.digest("SHA256", b)
      fixed_length_secure_compare(ha, hb) && a == b
    end
  end
end

# require "socket": the names (no sockets in this VM). Socket.gethostname
# answers "localhost".
unless Object.const_defined?(:Socket)
  class SocketError < StandardError; end unless Object.const_defined?(:SocketError)

  class BasicSocket < IO; end

  class Socket < BasicSocket
    AF_UNSPEC = 0
    PF_UNSPEC = 0
    AF_INET = 2
    PF_INET = 2
    AF_INET6 = 10
    PF_INET6 = 10
    SOCK_STREAM = 1
    SOCK_DGRAM = 2
    IPPROTO_TCP = 6
    IPPROTO_UDP = 17
    AI_PASSIVE = 1
    SOL_SOCKET = 1
    SO_REUSEADDR = 2

    def self.gethostname = "localhost"
  end

  class IPSocket < BasicSocket; end
  class TCPSocket < IPSocket; end
  class TCPServer < TCPSocket; end
end

# Where the VM has sockets (picoruby-socket), what CRuby's libraries ask of
# them beyond it (mqtt): TCPSocket.new with CRuby 3's arguments, getbyte
# where BasicSocket is an IO without it (the boards' picoruby-fmrb-io, so
# picoruby-socket's IOCompat is not taken in), and IO.select over ready?.
if Object.const_defined?(:TCPSocket) && TCPSocket.method_defined?(:ready?) &&
   !TCPSocket.private_method_defined?(:__compat_tcp_initialize)
  class TCPSocket
    alias_method :__compat_tcp_initialize, :initialize
    private :__compat_tcp_initialize

    # local_host, local_port and the timeouts are not the VM's to choose
    # (its socket has a connect timeout of its own)
    def initialize(host, port, _local_host = nil, _local_port = nil, connect_timeout: nil, resolv_timeout: nil,
                   open_timeout: nil, fast_fallback: nil)
      __compat_tcp_initialize(host, port)
    end
  end
end

if Object.const_defined?(:TCPSocket) && TCPSocket.method_defined?(:readpartial) &&
   !TCPSocket.method_defined?(:getbyte)
  class BasicSocket
    def getbyte
      readpartial(1).getbyte(0)
    rescue EOFError
      nil
    end

    def readbyte
      b = getbyte
      raise EOFError, "end of file reached" if b.nil?

      b
    end
  end
end

# A turn of a wait (IO.select, a socket's read): where the VM has CRuby's
# threads over mruby-task (mruby-task-thread) and the caller runs on a task
# that can be parked, the task sleeps and the other threads run meanwhile;
# elsewhere the whole VM waits (Machine.delay_ms), as before.
module CRubyCompat
  WAIT_TURN_MS = 10

  # whether a wait here can let the other threads run: on a task, not under
  # a C function, and some thread besides the main one was made
  def self.threads_wait?
    return false unless Object.const_defined?(:Thread) && Thread.respond_to?(:__parkable?)
    return false unless Thread.respond_to?(:__by_task) && Thread.__by_task.size > 1

    Thread.__on_task? && Thread.__parkable?
  end

  def self.wait_turn(ms = WAIT_TURN_MS)
    if threads_wait?
      sleep_ms(ms)
    elsif Object.const_defined?(:Machine) && Machine.respond_to?(:delay_ms)
      Machine.delay_ms(ms)
    end
  end
end

# Reading a socket without holding the VM (doc/rack_server N10). The VM's
# readpartial (TCP and TLS) blocks in C until data comes, and every task of
# the VM with it; where threads are running (CRubyCompat.threads_wait?) the
# read asks read_nonblock and waits a turn while nothing is there, up to the
# socket's own timeout (TCPSocket.timeout_ms), after which the blocking read
# decides. IO.select may have read one byte ahead to tell an ended
# connection from a quiet one (it says readable at the end, as CRuby's
# does): that byte is handed out first. read(n) and gets are made of
# readpartial, as CRuby's are of the same reads.
if Object.const_defined?(:TCPSocket) && TCPSocket.method_defined?(:read_nonblock) &&
   !CRubyCompat.const_defined?(:SocketWait)
  module CRubyCompat
    module SocketWait
      def readpartial(maxlen, outbuf = nil)
        s = __compat_take(maxlen)
        unless s
          raise EOFError, "end of file reached" if @__compat_eof

          if CRubyCompat.threads_wait?
            sec = (TCPSocket.respond_to?(:timeout_ms) ? TCPSocket.timeout_ms : 10_000) / 1000.0
            limit = Process.clock_gettime(Process::CLOCK_MONOTONIC) + sec
            while (s = super_nonblock(maxlen)).nil?
              break if closed? || Process.clock_gettime(Process::CLOCK_MONOTONIC) >= limit

              CRubyCompat.wait_turn
            end
          end
          s ||= super(maxlen)
        end
        outbuf ? outbuf.replace(s) : s
      end

      def read_nonblock(maxlen, outbuf = nil, exception: true)
        s = __compat_take(maxlen)
        unless s
          raise EOFError, "end of file reached" if @__compat_eof

          s = super_nonblock(maxlen)
          return(exception ? nil : :wait_readable) if s.nil?
        end
        outbuf ? outbuf.replace(s) : s
      end

      def ready?
        return true if @__compat_unread || @__compat_eof

        super
      end

      # read(length = nil, outbuf = nil): length bytes, fewer at the end, nil
      # when the connection had already ended; without length, all of it
      def read(length = nil, outbuf = nil)
        out = String.new
        if length.nil?
          begin
            out << readpartial(4096) while true
          rescue EOFError
            nil
          end
          return outbuf ? outbuf.replace(out) : out
        end
        raise ArgumentError, "negative length #{length} given" if length < 0

        begin
          out << readpartial(length - out.bytesize) while out.bytesize < length
        rescue EOFError
          nil
        end
        return nil if out.empty? && length > 0

        outbuf ? outbuf.replace(out) : out
      end

      def gets(sep = "\n", limit = nil, chomp: false)
        if sep.is_a?(Integer)
          limit = sep
          sep = "\n"
        end
        line = String.new
        begin
          while true
            line << readpartial(1)
            break if sep && line.end_with?(sep)
            break if limit && line.bytesize >= limit
          end
        rescue EOFError
          nil
        end
        return nil if line.empty?

        chomp && sep ? line.chomp(sep) : line
      end

      # For IO.select: data is there, or the connection has ended (a byte is
      # read ahead to tell; EOF is kept and answered by the next read)
      def __compat_readable?
        return true if @__compat_unread || @__compat_eof

        begin
          s = super_nonblock(1)
        rescue EOFError
          @__compat_eof = true
          return true
        end
        return false if s.nil?

        @__compat_unread = s
        true
      end

      private

      def super_nonblock(maxlen)
        __compat_read_nonblock(maxlen)
      end

      def __compat_take(maxlen)
        buf = @__compat_unread
        return nil unless buf

        if buf.bytesize <= maxlen
          @__compat_unread = nil
          return buf
        end
        @__compat_unread = buf.byteslice(maxlen, buf.bytesize - maxlen)
        buf.byteslice(0, maxlen)
      end
    end
  end

  [TCPSocket, (Object.const_defined?(:SSLSocket) ? SSLSocket : nil)].each do |k|
    next unless k && k.method_defined?(:read_nonblock)

    k.class_eval do
      alias_method :__compat_read_nonblock, :read_nonblock
      private :__compat_read_nonblock
      prepend CRubyCompat::SocketWait
    end
  end
end

# IO.select(readers, writers, errors, timeout): a reader is ready when it
# has data or has ended (a socket, above), says ready? or cannot say (a file
# always is); writers are always ready. While none is, it waits a turn
# (CRubyCompat.wait_turn: the other threads run, if there are any) up to
# timeout (seconds; nil waits on).
if Object.const_defined?(:Machine) && Machine.respond_to?(:delay_ms) && !IO.respond_to?(:select)
  class IO
    def self.select(readers, writers = nil, _errors = nil, timeout = nil)
      limit = timeout ? Process.clock_gettime(Process::CLOCK_MONOTONIC) + timeout : nil
      w = writers || []
      while true
        r = (readers || []).select do |io|
          if io.respond_to?(:__compat_readable?)
            io.__compat_readable?
          else
            !io.respond_to?(:ready?) || io.ready?
          end
        end
        return [r, w, []] unless r.empty? && w.empty?
        return nil if limit && Process.clock_gettime(Process::CLOCK_MONOTONIC) >= limit

        CRubyCompat.wait_turn
      end
    end
  end
end

# require "etc": what a library asks of the system's users and CPUs
unless Object.const_defined?(:Etc)
  module Etc
    def self.systmpdir = "/tmp"
    def self.nprocessors = 1
    def self.getlogin = nil
    def self.getpwuid(_uid = 0) = nil
    def self.getpwnam(name) = raise(ArgumentError, "can't find user for #{name}")
  end
end

# require "timeout": no thread to watch the clock here, so the block runs
# to its end
unless Object.const_defined?(:Timeout)
  module Timeout
    class ExitException < Exception; end # rubocop:disable Lint/InheritException
    class Error < RuntimeError; end

    def self.timeout(sec, _klass = nil, _message = nil)
      yield(sec)
    end

    def timeout(*args, &block) = Timeout.timeout(*args, &block)
  end
end

# The signals CRuby lists beside those the VM delivers (TERM, HUP ...): a
# library may trap them (Sinatra traps TERM); none arrives here, so the
# handler is kept and never called
if Object.const_defined?(:Signal) && Signal.const_defined?(:LIST) && Signal.const_defined?(:HANDLERS)
  { "HUP" => 1, "QUIT" => 3, "KILL" => 9, "USR1" => 10, "USR2" => 12, "PIPE" => 13, "ALRM" => 14,
    "TERM" => 15, "CHLD" => 17 }.each do |name, num|
    next if Signal::LIST.key?(name) || Signal::LIST.frozen?

    Signal::LIST[name] = num
    Signal::HANDLERS[num] ||= "DEFAULT"
  end
end
