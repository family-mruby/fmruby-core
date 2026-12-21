# Reading a socket without holding the VM (doc/rack_server N10). The VM's
# readpartial (TCP and TLS) blocks in C until data comes, and every task of
# the VM with it; where threads are running (FmrbThreadIO.threads_wait?) the
# read asks read_nonblock and waits a turn while nothing is there, up to the
# socket's own timeout (TCPSocket.timeout_ms), after which the blocking read
# decides. IO.select may have read one byte ahead to tell an ended
# connection from a quiet one (it says readable at the end, as CRuby's
# does): that byte is handed out first. read(n) and gets are made of
# readpartial, as CRuby's are of the same reads.
module FmrbThreadIO
  module SocketWait
    def readpartial(maxlen, outbuf = nil)
      s = __tio_take(maxlen)
      unless s
        raise EOFError, "end of file reached" if @__tio_eof

        if FmrbThreadIO.threads_wait?
          sec = (TCPSocket.respond_to?(:timeout_ms) ? TCPSocket.timeout_ms : 10_000) / 1000.0
          limit = Process.clock_gettime(Process::CLOCK_MONOTONIC) + sec
          while (s = super_nonblock(maxlen)).nil?
            break if closed? || Process.clock_gettime(Process::CLOCK_MONOTONIC) >= limit

            FmrbThreadIO.wait_turn
          end
        end
        s ||= super(maxlen)
      end
      outbuf ? outbuf.replace(s) : s
    end

    def read_nonblock(maxlen, outbuf = nil, exception: true)
      s = __tio_take(maxlen)
      unless s
        raise EOFError, "end of file reached" if @__tio_eof

        s = super_nonblock(maxlen)
        return(exception ? nil : :wait_readable) if s.nil?
      end
      outbuf ? outbuf.replace(s) : s
    end

    def ready?
      return true if @__tio_unread || @__tio_eof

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
    def __tio_readable?
      return true if @__tio_unread || @__tio_eof

      begin
        s = super_nonblock(1)
      rescue EOFError
        @__tio_eof = true
        return true
      end
      return false if s.nil?

      @__tio_unread = s
      true
    end

    private

    def super_nonblock(maxlen)
      __tio_read_nonblock(maxlen)
    end

    def __tio_take(maxlen)
      buf = @__tio_unread
      return nil unless buf

      if buf.bytesize <= maxlen
        @__tio_unread = nil
        return buf
      end
      @__tio_unread = buf.byteslice(maxlen, buf.bytesize - maxlen)
      buf.byteslice(0, maxlen)
    end
  end

  # What CRuby's libraries ask of the VM's sockets (picoruby-socket) beyond
  # them (mqtt), put on its classes once they are there: by this gem's own
  # initialization when the socket gem came first, else by
  # picoruby-fmrb-app's src/lazy_mrblib.c when the socket gem is set up
  # after this one. Each part once.
  def self.wrap_sockets
    return false unless __has?(:TCPSocket)

    tcp = ::TCPSocket
    # TCPSocket.new with CRuby 3's arguments: local_host, local_port and
    # the timeouts are not the VM's to choose (its socket has a connect
    # timeout of its own)
    if tcp.method_defined?(:ready?) && !tcp.private_method_defined?(:__tio_tcp_initialize)
      tcp.class_eval do
        alias_method :__tio_tcp_initialize, :initialize
        private :__tio_tcp_initialize

        def initialize(host, port, _local_host = nil, _local_port = nil, connect_timeout: nil, resolv_timeout: nil,
                       open_timeout: nil, fast_fallback: nil)
          __tio_tcp_initialize(host, port)
        end
      end
    end
    # getbyte where BasicSocket is an IO without it (the boards'
    # picoruby-fmrb-io, so picoruby-socket's IOCompat is not taken in)
    if tcp.method_defined?(:readpartial) && !tcp.method_defined?(:getbyte)
      ::BasicSocket.class_eval do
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
    [tcp, (__has?(:SSLSocket) ? ::SSLSocket : nil)].each do |k|
      next unless k && k.method_defined?(:read_nonblock)
      next if k.private_method_defined?(:__tio_read_nonblock)

      k.class_eval do
        alias_method :__tio_read_nonblock, :read_nonblock
        private :__tio_read_nonblock
        prepend FmrbThreadIO::SocketWait
      end
    end
    true
  end
end

FmrbThreadIO.wrap_sockets
