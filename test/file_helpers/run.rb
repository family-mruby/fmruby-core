#!/usr/bin/env ruby
# Host test for File.read, File.binread, File.write, File.readlines,
# File.foreach and File#gets / #each_line / #readlines / #read after gets
# (doc/file_helpers), the Ruby half in
# lib/gems/picoruby-fmrb-filesystem/mrblib/file.rb.
#
# The gem's file.rb is loaded into a module, so its File is a subclass of
# the host's IO (IO.sysopen and IO#read / #write / #close are the host's,
# standing in for picoruby-fmrb-io) and the host's own File is untouched.
# Every answer is compared with what CRuby's File gives for the same file.
# Two differences are the firmware's and are left out here: a missing file
# is a RuntimeError there (Errno::ENOENT in CRuby), and read(length) at the
# end gives "" there (nil in CRuby). The firmware's own C halves are checked
# on the sim, native and browser builds (doc/file_helpers/report/f1.md).
#
#   ruby test/file_helpers/run.rb        (or: rake file_helpers:test)

require "tmpdir"

ROOT = File.expand_path("../..", __dir__)

$failures = 0
$count = 0

def check(name, got, want)
  $count += 1
  return if got == want

  $failures += 1
  puts "FAIL #{name}: got #{got.inspect}, want #{want.inspect}"
end

FileGem = Module.new
FileGem.module_eval(File.read(File.join(ROOT, "lib/gems/picoruby-fmrb-filesystem/mrblib/file.rb")))
F = FileGem::File
# _seek / _tell are the gem's C (ports/esp32/fmrb_filesystem.c); the host's
# IO#seek / IO#pos stand in for them, as IO#read does for _read_c.
F.class_eval do
  def _seek(offset, whence)
    IO.instance_method(:seek).bind_call(self, offset, whence)
  end

  def _tell
    IO.instance_method(:pos).bind_call(self)
  end
end

SAMPLES = {
  "plain" => "one\ntwo\nthree\n",
  "no_last_nl" => "one\ntwo",
  "crlf" => "x\r\ny\n\nz\r",
  "empty" => "",
  "only_nl" => "\n\n",
  "utf8" => "あい\nう\nえお",
  "binary" => "\x00\x80\n\xff\xfe\n\x01".b,
}.freeze

Dir.mktmpdir do |dir|
  SAMPLES.each do |name, body|
    path = File.join(dir, name)
    File.binwrite(path, body)

    check("#{name} read", F.read(path).b, File.read(path).b)
    check("#{name} binread", F.binread(path).b, File.binread(path))
    [false, true].each do |chomp|
      tag = "#{name} chomp=#{chomp}"
      want = File.readlines(path, chomp: chomp)
      check("#{tag} File.readlines", F.readlines(path, chomp: chomp), want)

      got = []
      check("#{tag} File.foreach returns", F.foreach(path, chomp: chomp) { |l| got << l }, nil)
      check("#{tag} File.foreach lines", got, want)
      e = F.foreach(path, chomp: chomp)
      check("#{tag} File.foreach no block", [e.class, e.to_a], [Enumerator, want])

      F.open(path) do |f|
        got = []
        while (l = f.gets(chomp: chomp))
          got << l
        end
        check("#{tag} gets", got, want)
        check("#{tag} gets at end", f.gets(chomp: chomp), nil)
      end
      F.open(path) do |f|
        got = []
        check("#{tag} each_line returns self", f.each_line(chomp: chomp) { |l| got << l }.equal?(f), true)
        check("#{tag} each_line", got, want)
      end
      F.open(path) { |f| check("#{tag} each_line no block", f.each_line(chomp: chomp).to_a, want) }
      F.open(path) { |f| check("#{tag} readlines", f.readlines(chomp: chomp), want) }
    end

    # gets, then read: read carries on from the next line, as in CRuby.
    want = File.open(path) { |f| [f.gets, f.read] }
    got = F.open(path) { |f| [f.gets, f.read] }
    check("#{name} gets then read", got.map { |s| s&.b }, want.map { |s| s&.b })
    want = File.open(path) { |f| [f.gets, f.read(2), f.gets, f.readlines] }
    got = F.open(path) { |f| [f.gets, f.read(2), f.gets, f.readlines] }
    # read(2) at the end: nil in CRuby, "" on the firmware (and here,
    # where the gem's buffered read answers it).
    want[1] = "" if want[1].nil? && !got[1].nil?
    check("#{name} gets, read(2), gets, readlines", got.map { |s| s.is_a?(String) ? s.b : s },
          want.map { |s| s.is_a?(String) ? s.b : s })
  end

  # File.write: bytes written, the file replaced, to_s for non-Strings.
  path = File.join(dir, "w.txt")
  cpath = File.join(dir, "cw.txt")
  [["hello\n", "hello\n"], [123, "123"], ["", ""], ["あい", "あい"], [:sym, "sym"]].each do |data, body|
    File.binwrite(path, "something longer that must go\n")
    check("File.write(#{data.inspect}) returns", F.write(path, data), File.write(cpath, data))
    check("File.write(#{data.inspect}) body", File.binread(path), body.b)
  end

  # seek / pos / tell, also around gets's buffer, against CRuby's File.
  path = File.join(dir, "seek.txt")
  File.binwrite(path, "one\nあい\nthree\n")
  ops = lambda do |f|
    r = []
    r << f.pos
    r << f.read(4)
    r << f.tell
    r << f.seek(4)
    r << f.read(3)
    r << f.seek(-6, IO::SEEK_END)
    r << f.read
    r << f.pos
    r << f.seek(0)
    r << f.gets
    r << f.pos
    r << f.seek(2, IO::SEEK_CUR)
    r << f.pos
    r << f.gets
    r << f.seek(1)
    r << f.gets
    r << f.gets
    r << f.pos
    r.map { |x| x.is_a?(String) ? x.b : x }
  end
  check("seek/pos/tell", F.open(path) { |f| ops.call(f) }, File.open(path) { |f| ops.call(f) })

  # A closed File refuses gets, also with lines still buffered.
  path = File.join(dir, "plain")
  f = F.open(path)
  f.gets
  f.close
  err = begin
    f.gets
    nil
  rescue => e
    e.class
  end
  check("gets after close raises", err.nil?, false)
end

puts "file_helpers: #{$count - $failures}/#{$count} passed"
exit($failures.zero? ? 0 : 1)
