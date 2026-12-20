# Tempfile (require "tempfile"): a real file under Dir.tmpdir, opened for
# reading and writing, that hands the File's methods on (as CRuby's
# delegates them). Removed by unlink, close(true), close! or the block of
# Tempfile.create / Tempfile.open; there is no finalizer here, so a Tempfile
# never closed and unlinked stays until the VM ends.
unless Object.const_defined?(:Tempfile)
  class Tempfile
    # basename: "name" or ["prefix", "suffix"]
    def self.__path(basename, tmpdir)
      prefix, suffix = basename.is_a?(Array) ? basename : [basename.to_s, ""]
      dir = tmpdir || Dir.tmpdir
      loop do
        t = Time.now
        path = File.join(dir, "#{prefix}#{t.strftime('%Y%m%d')}-#{t.usec}-#{rand(0x100000000).to_s(36)}#{suffix}")
        return path unless File.exist?(path)
      end
    end

    def self.create(basename = "", tmpdir = nil, mode: 0, **opts)
      path = __path(basename, tmpdir)
      f = File.open(path, "w+b")
      f.set_encoding(opts[:encoding]) if opts[:encoding] && f.respond_to?(:set_encoding)
      return f unless block_given?

      begin
        yield f
      ensure
        f.close unless f.closed?
        File.delete(path) if File.exist?(path)
      end
    end

    def self.open(*args, **kw)
      t = new(*args, **kw)
      return t unless block_given?

      begin
        yield t
      ensure
        t.close
      end
    end

    def initialize(basename = "", tmpdir = nil, mode: 0, **opts)
      @path = Tempfile.__path(basename, tmpdir)
      @file = File.open(@path, "w+b")
      @file.set_encoding(opts[:encoding]) if opts[:encoding] && @file.respond_to?(:set_encoding)
      @unlinked = false
    end

    def path = @unlinked ? nil : @path
    def __getobj__ = @file

    def open
      @file.close unless @file.closed?
      @file = File.open(@path, "r+b")
      self
    end

    def close(unlink_now = false)
      @file.close unless @file.closed?
      unlink if unlink_now
      nil
    end

    def close!
      close(true)
    end

    def unlink
      return if @unlinked

      File.delete(@path) if File.exist?(@path)
      @unlinked = true
      nil
    end
    alias delete unlink

    def size
      @file.flush if @file.respond_to?(:flush) && !@file.closed?
      @file.closed? ? File.size(@path) : @file.size
    end
    alias length size

    # a mode of the file system (CRuby passes it on to File#chmod): nothing here
    def chmod(*) = 0

    def inspect = "#<Tempfile:#{@path}#{@file.closed? ? ' (closed)' : ''}>"

    def respond_to_missing?(name, priv = false) = @file.respond_to?(name, priv)

    def method_missing(name, *args, &blk)
      return super unless @file.respond_to?(name)

      @file.send(name, *args, &blk)
    end
  end
end
