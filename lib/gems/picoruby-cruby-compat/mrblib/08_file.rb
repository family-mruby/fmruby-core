# What CRuby's File and IO have that a VM's own File lacks: the Family mruby
# boards' File (picoruby-fmrb-filesystem) instead of mruby-io's. Each is
# defined only where missing, so on mruby-io (fmruby-web) nothing here
# changes anything.

class File
  # The open, lock and fnmatch flags as File's own constants (CRuby includes
  # File::Constants into IO)
  if const_defined?(:Constants) && !(self < self::Constants)
    include self::Constants
  end
  # CRuby's values, where the VM has none or another
  BINARY = 0 unless const_defined?(:BINARY)
  SHARE_DELETE = 0 unless const_defined?(:SHARE_DELETE)
  LOCK_SH = 1 unless const_defined?(:LOCK_SH)
  LOCK_EX = 2 unless const_defined?(:LOCK_EX)
  LOCK_NB = 4 unless const_defined?(:LOCK_NB)
  LOCK_UN = 8 unless const_defined?(:LOCK_UN)
  FNM_NOESCAPE = 1 unless const_defined?(:FNM_NOESCAPE)
  FNM_PATHNAME = 2 unless const_defined?(:FNM_PATHNAME)
  FNM_DOTMATCH = 4 unless const_defined?(:FNM_DOTMATCH)
  FNM_CASEFOLD = 8 unless const_defined?(:FNM_CASEFOLD)
  FNM_EXTGLOB = 16 unless const_defined?(:FNM_EXTGLOB)
  NULL = "/dev/null" unless const_defined?(:NULL, false) && self::NULL == "/dev/null"
end

class << File
  def size?(path) = (exist?(path) && !directory?(path) && (n = size(path)) > 0 ? n : nil) unless File.respond_to?(:size?)
  def readable?(path) = exist?(path) unless File.respond_to?(:readable?)
  def writable?(path) = exist?(path) unless File.respond_to?(:writable?)
  def symlink?(path) = false unless File.respond_to?(:symlink?)
  def zero?(path) = file?(path) && size(path) == 0 unless File.respond_to?(:zero?)
  def empty?(path) = zero?(path) unless File.respond_to?(:empty?)
  def absolute_path?(path) = path.to_s.start_with?("/") unless File.respond_to?(:absolute_path?)
  def absolute_path(path, dir = nil) = expand_path(path, dir || ".") unless File.respond_to?(:absolute_path)
  def realpath(path, dir = nil) = expand_path(path, dir || ".") unless File.respond_to?(:realpath)

  unless File.respond_to?(:identical?)
    def identical?(a, b)
      a = a.path if a.respond_to?(:path) && !a.is_a?(String)
      b = b.path if b.respond_to?(:path) && !b.is_a?(String)
      exist?(a) && exist?(b) && expand_path(a) == expand_path(b)
    end
  end

  unless File.respond_to?(:binwrite)
    def binwrite(path, data)
      open(path, "wb") { |f| f.write(data) }
      data.to_s.bytesize
    end
  end

  # The VM's File knows the modification time only (File.mtime); the
  # others are taken to be it
  def atime(path) = mtime(path) if File.respond_to?(:mtime) && !File.respond_to?(:atime)
  def ctime(path) = mtime(path) if File.respond_to?(:mtime) && !File.respond_to?(:ctime)

  unless File.respond_to?(:fnmatch)
    # fnmatch(pattern, path, flags): CRuby's shell-style match (*, ?,
    # [set], ** with FNM_PATHNAME, {a,b} with FNM_EXTGLOB, \ escapes), on
    # the VM's Regexp
    def fnmatch(pattern, path, flags = 0)
      pattern = pattern.to_str if !pattern.is_a?(String) && pattern.respond_to?(:to_str)
      path = path.to_str if !path.is_a?(String) && path.respond_to?(:to_str)
      pathname = flags & File::FNM_PATHNAME != 0
      dotmatch = flags & File::FNM_DOTMATCH != 0
      # a leading dot (of the path, or of a part with FNM_PATHNAME) is
      # matched only by a dot in the pattern
      unless dotmatch
        pparts = pathname ? path.split("/", -1) : [path]
        tparts = pathname ? pattern.split("/", -1) : [pattern]
        i = 0
        while i < pparts.size
          t = tparts[i] || tparts.last.to_s
          return false if pparts[i].start_with?(".") && !t.start_with?(".") && t != "**"
          i += 1
        end
      end
      re = __fnmatch_regexp(pattern, flags)
      !re.match(path).nil?
    end

    def fnmatch?(pattern, path, flags = 0) = fnmatch(pattern, path, flags)

    def __fnmatch_regexp(pattern, flags)
      pathname = flags & File::FNM_PATHNAME != 0
      noescape = flags & File::FNM_NOESCAPE != 0
      extglob = flags & File::FNM_EXTGLOB != 0
      any = pathname ? "[^/]" : "."
      out = +""
      i = 0
      n = pattern.size
      depth = 0
      while i < n
        c = pattern[i]
        if c == "\\" && !noescape && i + 1 < n
          out << Regexp.escape(pattern[i + 1])
          i += 2
          next
        elsif c == "*"
          if pathname && pattern[i, 3] == "**/" && (i == 0 || pattern[i - 1] == "/")
            out << "(?:[^/]*/)*"
            i += 3
            next
          end
          out << "#{any}*"
        elsif c == "?"
          out << any
        elsif c == "["
          close = pattern.index("]", i + 2)
          if close
            set = pattern[(i + 1)...close]
            set = "^" + set[1..] if set.start_with?("!")
            out << "[#{set.gsub('\\', '\\\\\\\\')}]"
            i = close + 1
            next
          end
          out << "\\["
        elsif c == "{" && extglob
          out << "(?:"
          depth += 1
        elsif c == "}" && extglob && depth > 0
          out << ")"
          depth -= 1
        elsif c == "," && extglob && depth > 0
          out << "|"
        else
          out << Regexp.escape(c)
        end
        i += 1
      end
      Regexp.new("\\A#{out}\\z", flags & File::FNM_CASEFOLD != 0 ? Regexp::IGNORECASE : 0)
    end
  end
end

class << IO
  def read(path, *args) = File.open(path, "rb") { |f| f.read(*args) } unless IO.respond_to?(:read)
  def binread(path, *args) = File.open(path, "rb") { |f| f.read(*args) } unless IO.respond_to?(:binread)
end

class IO
  # A VM whose IO keeps no file descriptor: CRuby's answer for an IO
  # without one (logger's log_device.rb takes this to mean that File.new
  # cannot take path:, and goes another way)
  def fileno = raise(IOError, "this IO has no file descriptor") unless method_defined?(:fileno)
end

# The boards' File (picoruby-fmrb-filesystem) gives "" at the end where
# CRuby's read(length) gives nil, and a UTF-8 string where CRuby's gives a
# binary one (so length counts bytes; rack's Rack::Files reads a file in
# parts that way and would read past the end). As CRuby, for the VM that
# runs CRuby's libraries; read without a length is left as it is.
if File.method_defined?(:_read_c)
  class File
    alias_method :__compat_read, :read

    def read(length = nil, outbuf = nil)
      s = __compat_read(*(length ? [length] : []))
      if length
        return nil if s.empty? && length > 0
        s.force_encoding("BINARY") if s.respond_to?(:force_encoding)
      end
      outbuf ? outbuf.replace(s) : s
    end

    # getbyte and readbyte (midilib reads a .mid a byte at a time): the
    # rest of the file is read once into the buffer gets keeps (file.rb),
    # so pos, seek and read carry on from the byte after
    unless method_defined?(:getbyte)
      def getbyte
        buf = @_lbuf
        unless buf
          buf = _read_c
          return nil if buf.bytesize == 0

          @_lbuf = buf
          @_lpos = 0
        end
        pos = @_lpos
        b = buf.getbyte(pos)
        pos += 1
        if pos >= buf.bytesize
          @_lbuf = nil
        else
          @_lpos = pos
        end
        b
      end
    end

    unless method_defined?(:readbyte)
      def readbyte
        b = getbyte
        raise EOFError, "end of file reached" if b.nil?

        b
      end
    end
  end
end

class IO
  # putc: an Integer writes its low byte (midilib writes a .mid that way),
  # a String its first character
  unless method_defined?(:putc)
    def putc(c)
      write(c.is_a?(Integer) ? (c & 0xff).chr : c.to_s[0].to_s)
      c
    end
  end
end
