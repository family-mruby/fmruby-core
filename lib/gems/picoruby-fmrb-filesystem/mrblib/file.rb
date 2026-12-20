# File class for FMRuby
# Path manipulation methods ported from picoruby-posix-io
# File I/O and test methods implemented in C (src/fmrb_filesystem.c)

class File < IO
  # File separator constant
  SEPARATOR = "/"
  ALT_SEPARATOR = nil  # Not Windows

  attr_accessor :path

  # File::Constants module is defined in C (src/fmrb_filesystem.c)
  # and includes both FNM_* and file open mode constants

  # Accept either an integer fd or a path. For a path, sysopen first and then
  # delegate to the inherited IO.new(fd, mode). Matches picoruby-posix-io /
  # CRuby semantics so IO#read/#write/#close dispatch works unchanged.
  def self.new(fd_or_path, mode = "r", perm = 0666)
    if fd_or_path.is_a? Integer
      super(fd_or_path, mode)
    else
      fd = IO.sysopen(fd_or_path, mode, perm)
      instance = super(fd, mode)
      instance.path = fd_or_path
      instance
    end
  end

  # Open a file
  def self.open(path, mode = "r", &block)
    file = new(path, mode)
    if block
      begin
        block.call(file)
      ensure
        file.close unless file.closed?
      end
    else
      file
    end
  end

  # Join path components
  def self.join(*names)
    return "" if names.empty?

    names = names.map do |name|
      case name
      when String
        name
      when Array
        if names == name
          raise ArgumentError, "recursive array"
        end
        join(*name)
      else
        raise TypeError, "no implicit conversion of #{name.class} into String"
      end
    end

    return names[0] if names.size == 1

    if names[0][-1] == File::SEPARATOR
      s = names[0][0, names[0].size - 1]
    else
      s = names[0].dup
    end

    s = s.to_s

    (1..names.size-2).each { |i|
      t = names[i]
      if t[0] == File::SEPARATOR && t[-1] == File::SEPARATOR
        t = t[1, t.size - 2]
      elsif t[0] == File::SEPARATOR
        t = t[1, t.size - 1]
      elsif t[-1] == File::SEPARATOR
        t = t[0, t.size - 1]
      end
      t = t.to_s
      s += File::SEPARATOR + t if t != ""
    }
    if names[-1][0] == File::SEPARATOR
      s += File::SEPARATOR + names[-1][1, names[-1].size - 1].to_s
    else
      s += File::SEPARATOR + names[-1]
    end
    s
  end

  # Internal helper for expand_path
  def self._concat_path(path, base_path)
    if path[0] == "/" || path[1] == ':' # Windows root!
      expanded_path = path
    elsif path[0] == "~"
      if (path[1] == "/" || path[1] == nil)
        dir = path[1, path.size]
        home_dir = ENV["HOME"]

        unless home_dir
          raise ArgumentError, "couldn't find HOME environment -- expanding '~'"
        end

        expanded_path = home_dir
        expanded_path += dir if dir
        expanded_path += "/"
      else
        # ~username expansion not supported in embedded environment
        raise ArgumentError, "~username expansion not supported"
      end
    else
      # The base of a relative path is the app's working directory
      # (Dir.chdir; File._getwd is the same value as Dir.getwd).
      expanded_path = _concat_path(base_path, File._getwd)
      expanded_path += "/" + path
    end

    expanded_path
  end

  # Expand path to absolute path
  def self.expand_path(path, default_dir = '.')
    expanded_path = _concat_path(path, default_dir)
    drive_prefix = ""
    if File::ALT_SEPARATOR && expanded_path.size > 2 && ("A".."Z")===(expanded_path[0]&.upcase) && expanded_path[1] == ":"
      drive_prefix = expanded_path[0, 2].to_s
      expanded_path = expanded_path[2, expanded_path.size]
    end
    expand_path_array = []
    if File::ALT_SEPARATOR && expanded_path&.include?(File::ALT_SEPARATOR)
      expand_path = expanded_path.gsub(File::ALT_SEPARATOR, '/')
    end
    while expanded_path&.include?('//')
      expanded_path = expanded_path.gsub('//', '/')
    end

    if expanded_path != "/"
      expanded_path&.split('/')&.each do |path_token|
        if path_token == '..'
          if expand_path_array.size > 1
            expand_path_array.pop
          end
        elsif path_token == '.'
          # nothing to do.
        else
          expand_path_array << path_token
        end
      end

      expanded_path = expand_path_array.join("/")
      if expanded_path.empty?
        expanded_path = '/'
      end
    end
    if drive_prefix.empty?
      expanded_path.to_s
    else
      drive_prefix + expanded_path&.gsub("/", File::ALT_SEPARATOR).to_s
    end
  end

  # Extract basename from path
  def self.basename(path, suffix = '')
    raise ArgumentError, "path contains null byte" if path.include?("\0")

    # Remove trailing slashes
    while path.size > 1 && path[-1] == '/'
      path = path[0, path.size - 1]
    end

    # If path is just "/", return "/"
    return '/' if path == '/'

    # Extract basename
    last_slash = path.rindex('/')
    if last_slash
      basename = path[last_slash + 1, path.size]
    else
      basename = path
    end

    # Remove suffix if provided
    if !suffix.empty? && basename.end_with?(suffix) && suffix != basename
      basename = basename[0, basename.size - suffix.size]
    end

    basename
  end

  # Extract dirname from path
  def self.dirname(path, level = 1)
    raise ArgumentError, "negative level: #{level}" if level < 0

    result = path
    level.times do
      # Remove trailing slashes
      while result.size > 1 && result[-1] == '/'
        result = result[0, result.size - 1]
      end

      # If result is just "/", return "/"
      break if result == '/'

      # Find last slash
      last_slash = result.rindex('/')
      if last_slash.nil?
        result = '.'
        break
      elsif last_slash == 0
        result = '/'
        break
      else
        result = result[0, last_slash]
      end
    end

    result
  end

  # Extract file extension
  def self.extname(filename)
    fname = self.basename(filename)
    epos = fname.rindex('.')
    return '' if epos == 0 || epos.nil?
    return fname[epos, fname.size - epos]
  end

  # File.path(name): the name as a String (identity function for strings).
  # An open File's own path is the instance reader (attr_accessor :path);
  # this is the class method only, so it never reads a class-level @path.
  def self.path(filename = nil)
    raise ArgumentError, "missing filename" if filename.nil?
    if filename.is_a?(String)
      filename
    else
      raise TypeError, "no implicit conversion of #{filename.class} into String"
    end
  end

  # ---- Reading and writing by path, and by line (doc/file_helpers) ----------
  #
  # CRuby's File.read, File.write, File.readlines, File.foreach and the
  # line readers of an open File, written over File.new / read / write /
  # close. Each opens and closes without a block (a block call is slow on
  # the boards). A missing file raises what File.new raises (RuntimeError
  # "failed to open file: path"; there is no Errno). The line readers read
  # what is left of the file in one go and cut it by "\n": they are meant
  # for small settings and save files, not for big ones. Lines are cut by
  # bytes (byteindex / byteslice), so binary data and UTF-8 come out as
  # they are in the file.

  # The whole file as a String ("" for an empty file).
  def self.read(path)
    f = new(path, "r")
    begin
      f.read
    ensure
      f.close
    end
  end

  # Same as File.read: a String here is bytes as they are in the file.
  def self.binread(path)
    read(path)
  end

  # Write data (to_s unless a String) in place of what was there, creating
  # the file when missing. Returns the number of bytes written.
  def self.write(path, data)
    data = data.to_s unless data.is_a?(String)
    f = new(path, "w")
    begin
      f.write(data)
    ensure
      f.close
    end
  end

  # The lines of the file, each with its "\n" (without it on chomp: true).
  def self.readlines(path, chomp: false)
    str = read(path)
    lines = []
    pos = 0
    n = str.bytesize
    while pos < n
      e = _line_end(str, pos, n)
      lines << _line_cut(str, pos, e, chomp)
      pos = e
    end
    lines
  end

  # Give each line to the block and return nil; an Enumerator without one.
  def self.foreach(path, chomp: false, &block)
    return to_enum(:foreach, path, chomp: chomp) unless block

    str = read(path)
    pos = 0
    n = str.bytesize
    while pos < n
      e = _line_end(str, pos, n)
      block.call(_line_cut(str, pos, e, chomp))
      pos = e
    end
    nil
  end

  # The byte offset just past the line that starts at pos. byteindex
  # refuses an offset inside a UTF-8 character (read(length) after gets can
  # stop there), so continuation bytes are stepped over first; none is "\n".
  def self._line_end(str, pos, n)
    while pos < n
      b = str.getbyte(pos)
      break if b < 0x80 || b >= 0xc0

      pos += 1
    end
    nl = str.byteindex("\n", pos)
    nl ? nl + 1 : n
  end

  # The line from pos to e; on chomp its "\n" or "\r\n" is dropped (a lone
  # "\r" stays, as in CRuby).
  def self._line_cut(str, pos, e, chomp)
    len = e - pos
    if chomp && len > 0 && str.getbyte(e - 1) == 10
      len -= 1
      len -= 1 if len > 0 && str.getbyte(e - 2) == 13
    end
    str.byteslice(pos, len)
  end

  # File#read in C; the Ruby read below gives out the lines gets has taken
  # in and not given yet first.
  alias _read_c read

  # Read what is left of the file, or length bytes of it. After gets this
  # carries on from the next line, as in CRuby. At the end it gives "" (not
  # nil), as File#read in C does.
  def read(length = nil)
    buf = @_lbuf
    unless buf
      return length ? _read_c(length) : _read_c
    end
    raise RuntimeError, "closed stream" if closed?

    pos = @_lpos
    rest = buf.bytesize - pos
    if length.nil? || length >= rest
      @_lbuf = nil
      out = buf.byteslice(pos, rest)
      return out
    end
    return "" if length <= 0

    @_lpos = pos + length
    buf.byteslice(pos, length)
  end

  # The next line with its "\n" (without it on chomp: true), nil at the end.
  def gets(chomp: false)
    buf = @_lbuf
    if buf
      raise RuntimeError, "closed stream" if closed?
    else
      buf = _read_c
      return nil if buf.bytesize == 0

      @_lbuf = buf
      @_lpos = 0
    end
    pos = @_lpos
    n = buf.bytesize
    e = File._line_end(buf, pos, n)
    if e >= n
      @_lbuf = nil
    else
      @_lpos = e
    end
    File._line_cut(buf, pos, e, chomp)
  end

  # Give each line left to the block and return self; an Enumerator
  # without one.
  def each_line(chomp: false, &block)
    return to_enum(:each_line, chomp: chomp) unless block

    while (line = gets(chomp: chomp))
      block.call(line)
    end
    self
  end

  # The lines left, as an Array.
  def readlines(chomp: false)
    lines = []
    while (line = gets(chomp: chomp))
      lines << line
    end
    lines
  end

  # ---- Position (_seek / _tell in C) ----------------------------------------
  #
  # gets reads all that is left into @_lbuf, so the file's own position is
  # past what has been given out: pos takes off what is still buffered, and
  # seek drops the buffer (a move from the current position counts from
  # where the caller has read up to).

  # Move to offset (whence: IO::SEEK_SET, IO::SEEK_CUR or IO::SEEK_END).
  # Returns 0.
  def seek(offset, whence = IO::SEEK_SET)
    buf = @_lbuf
    if buf
      offset -= buf.bytesize - @_lpos if whence == IO::SEEK_CUR
      @_lbuf = nil
    end
    _seek(offset, whence)
  end

  # The position in bytes from the start of the file.
  def pos
    t = _tell
    buf = @_lbuf
    buf ? t - (buf.bytesize - @_lpos) : t
  end

  alias tell pos

  # Following methods are implemented in C (ports/esp32/fmrb_filesystem.c):
  # - File._getwd (the working directory, for expand_path)
  # - File.file?(path)
  # - File.exist?(path)
  # - File.directory?(path)
  # - File.size(path)
end
