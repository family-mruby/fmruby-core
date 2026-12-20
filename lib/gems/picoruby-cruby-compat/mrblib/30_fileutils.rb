# FileUtils and Dir.mktmpdir over File and Dir. The option hashes (verbose:,
# noop:, force: ...) are taken and not acted on, except that the *_f and
# *_rf forms do not raise for a missing file.
module FileUtils
  module_function

  def __list(x) = x.is_a?(Array) ? x : [x]

  def pwd = Dir.pwd

  def mkdir(dirs, **)
    __list(dirs).each { |d| Dir.mkdir(d) }
    nil
  end

  def mkdir_p(dirs, **)
    __list(dirs).each do |d|
      d = d.to_s
      next if File.directory?(d)
      parent = File.dirname(d)
      mkdir_p(parent) unless parent == d || File.directory?(parent)
      Dir.mkdir(d) unless File.directory?(d)
    end
    nil
  end
  alias makedirs mkdir_p
  alias mkpath mkdir_p

  def cp(src, dest, **)
    __list(src).each do |s|
      d = File.directory?(dest) ? File.join(dest, File.basename(s)) : dest
      File.open(s, "rb") { |i| File.open(d, "wb") { |o| o.write(i.read) } }
    end
    nil
  end
  alias copy cp

  def cp_r(src, dest, **)
    __list(src).each do |s|
      if File.directory?(s)
        d = File.directory?(dest) ? File.join(dest, File.basename(s)) : dest
        mkdir_p(d)
        Dir.children(s).each { |c| cp_r(File.join(s, c), d) }
      else
        cp(s, dest)
      end
    end
    nil
  end

  def mv(src, dest, **)
    __list(src).each do |s|
      d = File.directory?(dest) ? File.join(dest, File.basename(s)) : dest
      File.rename(s, d)
    end
    nil
  end
  alias move mv

  def rm(list, force: false, **)
    __list(list).each do |f|
      next if force && !File.exist?(f) && !File.symlink?(f)
      File.delete(f)
    end
    nil
  end
  alias remove rm

  def rm_f(list, **) = rm(list, force: true)
  alias safe_unlink rm_f

  # A symbolic link is removed itself, never what it points at.
  def rm_r(list, force: false, **)
    __list(list).each do |f|
      if File.symlink?(f)
        File.delete(f)
      elsif File.directory?(f)
        Dir.children(f).each { |c| rm_r(File.join(f, c), force: force) }
        Dir.rmdir(f)
      elsif File.exist?(f)
        File.delete(f)
      elsif !force
        raise Errno::ENOENT, f
      end
    end
    nil
  end

  def rm_rf(list, **) = rm_r(list, force: true)
  alias rmtree rm_rf
  alias remove_entry rm_rf
  alias remove_entry_secure rm_rf

  def rmdir(list, **)
    __list(list).each { |d| Dir.rmdir(d) }
    nil
  end

  def touch(list, **)
    __list(list).each { |f| File.open(f, "ab") { } }
    nil
  end

  def compare_file(a, b) = File.binread(a) == File.binread(b)
  alias identical? compare_file
  alias cmp compare_file
end

class Dir
  def self.tmpdir
    t = ENV["TMPDIR"] if Object.const_defined?(:ENV)
    t && !t.empty? && File.directory?(t) ? t : "/tmp"
  end

  def self.mktmpdir(prefix_suffix = nil, tmpdir = nil)
    prefix, suffix = prefix_suffix.is_a?(Array) ? prefix_suffix : [prefix_suffix || "d", ""]
    base = tmpdir || Dir.tmpdir
    path = nil
    loop do
      t = Time.now
      path = File.join(base, "#{prefix}#{t.strftime('%Y%m%d')}-#{t.usec}-#{rand(0x100000000).to_s(36)}#{suffix}")
      break unless File.exist?(path)
    end
    Dir.mkdir(path)
    return path unless block_given?

    begin
      yield path
    ensure
      FileUtils.rm_rf(path)
    end
  end
end
