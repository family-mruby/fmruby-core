# StringIO over a String, by bytes. Writing goes at the position (append
# mode at the end), into the string given, as CRuby's does.
unless Object.const_defined?(:StringIO)
  class StringIO
    include Enumerable

    attr_reader :string
    attr_accessor :lineno

    def self.open(string = String.new, mode = nil)
      io = new(string, mode)
      return io unless block_given?
      yield io
    end

    def initialize(string = String.new, mode = nil)
      @string = string
      @mode = mode.to_s
      @pos = 0
      @lineno = 0
      @closed = false
      @string.replace("") if @mode.start_with?("w") && !@string.frozen?
      @pos = @string.bytesize if @mode.start_with?("a")
    end

    def string=(s)
      @string = s
      @pos = 0
      s
    end

    def pos = @pos
    alias tell pos

    def pos=(n)
      raise Errno::EINVAL, "Invalid argument" if n < 0
      @pos = n
    end

    def seek(off, whence = 0)
      base = case whence
             when 1, :CUR then @pos
             when 2, :END then @string.bytesize
             else 0
             end
      self.pos = base + off
      0
    end

    def rewind
      @pos = 0
      @lineno = 0
      0
    end

    def size = @string.bytesize
    alias length size
    def eof? = @pos >= @string.bytesize
    alias eof eof?

    def read(len = nil, outbuf = nil)
      rest = @string.bytesize - @pos
      rest = 0 if rest < 0
      if len.nil?
        s = @string.byteslice(@pos, rest) || String.new
        @pos += s.bytesize
      else
        return (len == 0 ? String.new : nil) if rest == 0
        s = @string.byteslice(@pos, len)
        @pos += s.bytesize
        s = s.b
      end
      outbuf ? outbuf.replace(s) : s
    end

    def read_nonblock(len, outbuf = nil, **) = read(len, outbuf)
    def readpartial(len, outbuf = nil) = read(len, outbuf) || raise(EOFError, "end of file reached")
    def sysread(len = nil, outbuf = nil) = read(len, outbuf)

    def getc
      return nil if eof?
      c = @string.byteslice(@pos, @string.bytesize - @pos)[0]
      @pos += c.bytesize
      c
    end

    def getbyte
      return nil if eof?
      b = @string.getbyte(@pos)
      @pos += 1
      b
    end

    def each_byte
      while (b = getbyte)
        yield b
      end
      self
    end

    def ungetc(c)
      return nil if c.nil?
      c = c.chr if c.is_a?(Integer)
      if @pos >= c.bytesize && @string.byteslice(@pos - c.bytesize, c.bytesize) == c
        @pos -= c.bytesize
      else
        head = @string.byteslice(0, @pos)
        tail = @string.byteslice(@pos, @string.bytesize - @pos) || ""
        @string.replace(head + c + tail)
      end
      nil
    end
    alias ungetbyte ungetc

    def gets(sep = "\n", limit = nil, chomp: false)
      if sep.is_a?(Integer)
        limit = sep
        sep = "\n"
      end
      return nil if eof?
      rest = @string.byteslice(@pos, @string.bytesize - @pos)
      if sep.nil?
        line = rest
      else
        sep = "\n\n" if sep == ""
        i = rest.byteindex(sep)
        line = i ? rest.byteslice(0, i + sep.bytesize) : rest
      end
      line = line.byteslice(0, limit) if limit && limit >= 0 && line.bytesize > limit
      @pos += line.bytesize
      @lineno += 1
      chomp && sep ? line.delete_suffix(sep) : line
    end

    def readline(*a, **kw) = gets(*a, **kw) || raise(EOFError, "end of file reached")

    def each_line(sep = "\n", limit = nil, chomp: false)
      return to_enum(:each_line, sep, limit, chomp: chomp) unless block_given?
      while (l = gets(sep, limit, chomp: chomp))
        yield l
      end
      self
    end
    alias each each_line

    def readlines(sep = "\n", limit = nil, chomp: false)
      out = []
      each_line(sep, limit, chomp: chomp) { |l| out << l }
      out
    end

    def write(*objs)
      n = 0
      objs.each do |o|
        s = o.to_s
        if @pos == @string.bytesize
          @string << s
        else
          if @pos > @string.bytesize
            @string << ("\0" * (@pos - @string.bytesize))
            @string << s
          else
            head = @string.byteslice(0, @pos)
            tail = @string.byteslice(@pos + s.bytesize, @string.bytesize) || ""
            @string.replace(head + s + tail)
          end
        end
        @pos += s.bytesize
        n += s.bytesize
      end
      n
    end
    alias syswrite write
    alias write_nonblock write

    def <<(obj)
      write(obj)
      self
    end

    def print(*objs)
      objs.each { |o| write(o.to_s) }
      nil
    end

    def puts(*objs)
      if objs.empty?
        write("\n")
        return nil
      end
      objs.each do |o|
        if o.is_a?(Array)
          o.flatten.each { |x| puts(x) }
          next
        end
        s = o.nil? ? "" : o.to_s
        write(s)
        write("\n") unless s.end_with?("\n")
      end
      nil
    end

    def printf(fmt, *args)
      write(format(fmt, *args))
      nil
    end

    def putc(c)
      write(c.is_a?(Integer) ? (c & 0xff).chr : c.to_s[0])
      c
    end

    def truncate(len)
      if len < @string.bytesize
        @string.replace(@string.byteslice(0, len))
      else
        @string << ("\0" * (len - @string.bytesize))
      end
      0
    end

    def close
      @closed = true
      nil
    end

    def close_read = nil
    def close_write = nil
    def closed? = @closed
    def closed_read? = @closed
    def closed_write? = @closed
    # The encoding given is remembered and given back (and put on the
    # string, as CRuby's does); without one, the string's
    def set_encoding(ext, *)
      ext = Encoding.find(ext.split(":").first) if ext.is_a?(String) && Encoding.respond_to?(:find)
      @external_encoding = ext
      @string.force_encoding(ext) if ext && !@string.frozen?
      self
    end
    def set_encoding_by_bom = nil
    def external_encoding = @external_encoding || (@string.respond_to?(:encoding) ? @string.encoding : nil)
    def internal_encoding = nil
    def binmode
      set_encoding(Encoding::BINARY)
    end
    def sync = true
    def sync=(v)
      v
    end
    def flush = self
    def fsync = 0
    def fileno = nil
    def tty? = false
    alias isatty tty?
    def pid = nil
    def fcntl(*) = raise(NotImplementedError, "fcntl")
  end
end
