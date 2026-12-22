#!/usr/bin/env ruby
# Host tests for the File Manager's paste: files and folders
# (main/ruby/kernel/system_desktop/file_copy.rb and the copy and paste of
# file_manager.rb).
#
# Both mixins are plain Ruby over File and Dir, so the shipped files run here
# on a scratch directory with the drawing side stubbed out.
#
#   ruby test/file_copy/run.rb   (or: rake file_copy:test)

require "tmpdir"
require "fileutils"

$failed = 0
def check(what, got, want)
  if got == want
    puts "  ok   #{what}"
  else
    puts "  FAIL #{what}: got #{got.inspect}, want #{want.inspect}"
    $failed += 1
  end
end

module Log
  def self.info(_m); end
  def self.warn(_m); end
  def self.error(_m); end
end

module FmrbConst
  def self.const_missing(_n) = 0
end

# The clock moves 1 ms each time it is read, so a slice is the same number of
# steps on any machine.
module Machine
  @us = 0
  def self.uptime_us = @us += 1000
  def self.board_millis = @us / 1000
end

module FmrbApp
  def self.path_read_only?(path) = path.include?("/ro/")
end

ROOT = File.expand_path("../..", __dir__)
load File.join(ROOT, "main/ruby/kernel/system_desktop/file_manager.rb")
load File.join(ROOT, "main/ruby/kernel/system_desktop/file_copy.rb")

class Desk
  include FileManagerMixin
  include FileCopyMixin
  attr_reader :notices, :file_manager_entries, :fcopy_done
  attr_accessor :file_manager_selected, :file_manager_dir

  def initialize(dir)
    @notices = []
    @fcopy_active = false
    @file_manager_open = true
    @fmgr_copy_path = nil
    go(dir)
  end

  def draw_foreground; end
  def request_early_update; end
  def fmgr_notice(message) = (@notices << message; nil)

  def go(dir)
    @file_manager_dir = dir
    scan_file_manager_dir
  end

  def pick(name) = @file_manager_entries.index { |e| e[:name] == name }

  # Copy name where the File Manager is, paste it in dir. Returns the notices.
  def copy_to(name, dir)
    @notices = []
    fmgr_copy_file(pick(name))
    go(dir)
    fmgr_paste_file
    run
    @notices
  end

  def run(max = 20_000)
    max.times { return unless tick_file_copy }
    raise "the copy did not end"
  end
end

def tree(dir)
  Dir.glob("**/*", File::FNM_DOTMATCH, base: dir).reject { |f| f == "." || f.end_with?("/.") }.sort.map do |f|
    path = File.join(dir, f)
    File.directory?(path) ? [f, :dir] : [f, File.binread(path)]
  end
end

Dir.mktmpdir("file_copy") do |top|
  src = "#{top}/from/app"
  FileUtils.mkdir_p(["#{src}/lib/deep", "#{src}/empty", "#{top}/to", "#{top}/ro/x"])
  File.binwrite("#{src}/a.rb", "puts 1\n")
  File.binwrite("#{src}/zero", "")
  File.binwrite("#{src}/chunk", "x" * FileCopyMixin::FCOPY_CHUNK)
  File.binwrite("#{src}/lib/all.bin", (0..255).to_a.pack("C*") * 100)
  File.binwrite("#{src}/lib/deep/kana.txt", "かな" * 3000)

  d = Desk.new("#{top}/from")
  check "a folder: no notice", d.copy_to("app", "#{top}/to"), []
  check "a folder: the same tree", tree("#{top}/to/app"), tree(src)
  check "a folder: the files counted", d.fcopy_done, 5
  check "the list shows it", d.pick("app").nil?, false

  # A folder of the name is added to, a file of the name is replaced.
  File.binwrite("#{top}/to/app/mine", "kept")
  File.binwrite("#{top}/to/app/a.rb", "a much longer older version\n")
  d.go("#{top}/from")
  check "again: no notice", d.copy_to("app", "#{top}/to"), []
  check "again: my own file stays", File.read("#{top}/to/app/mine"), "kept"
  check "again: the file is replaced", File.read("#{top}/to/app/a.rb"), "puts 1\n"

  d.go(src)
  check "one file", d.copy_to("chunk", "#{top}/to"), []
  check "one file: its content", File.binread("#{top}/to/chunk") == File.binread("#{src}/chunk"), true

  before = tree(top)
  d.go("#{top}/from")
  check "into itself", d.copy_to("app", src).size, 1
  d.go("#{top}/from")
  check "into a folder inside it", d.copy_to("app", "#{src}/lib").size, 1
  d.go("#{top}/from")
  check "where it is", d.copy_to("app", "#{top}/from").size, 1
  d.go("#{top}/from")
  check "a read-only place", d.copy_to("app", "#{top}/ro/x").size, 1
  check "none of these wrote anything", tree(top), before

  # A name that only starts like the folder's is another folder.
  FileUtils.mkdir_p("#{top}/from/app2")
  d.go("#{top}/from")
  check "a neighbour whose name begins the same", d.copy_to("app", "#{top}/from/app2"), []
  check "the neighbour has it", tree("#{top}/from/app2/app"), tree(src)

  # The parent row is not something to copy.
  d.go(src)
  d.fmgr_copy_file(d.pick(".."))
  check "the parent row", d.instance_variable_get(:@fmgr_copy_path).to_s.end_with?(".."), false

  # A file where the folder should go, and a folder where the file should.
  FileUtils.mkdir_p("#{top}/clash/a.rb")
  File.write("#{top}/clash/app", "a file")
  d.go("#{top}/from")
  check "a file has the folder's name", d.copy_to("app", "#{top}/clash").size, 1
  check "that file stays", File.read("#{top}/clash/app"), "a file"
  d.go(src)
  check "a folder has the file's name", d.copy_to("a.rb", "#{top}/clash").size, 1
  check "that folder stays", File.directory?("#{top}/clash/a.rb"), true

  # A link back up does not go on for ever.
  FileUtils.mkdir_p("#{top}/from/loop")
  File.symlink("#{top}/from/loop", "#{top}/from/loop/again")
  d.go("#{top}/from")
  check "a link to its own folder ends with a notice", d.copy_to("loop", "#{top}/to").size, 1

  # The disk fills up: what arrived is shorter than what was read.
  class File
    class << self
      alias_method :real_size, :size
      def size(path) = path.end_with?("/full/app/lib/all.bin") ? 10 : real_size(path)
    end
  end
  FileUtils.mkdir_p("#{top}/full")
  d.go("#{top}/from")
  check "a short write is told", d.copy_to("app", "#{top}/full").size, 1
  check "half a file is not left", File.exist?("#{top}/full/app/lib/all.bin"), false

  # While one runs: a second paste is refused, moving on is not undone.
  big = "#{top}/from/big"
  FileUtils.mkdir_p(big)
  File.binwrite("#{big}/data", "0123456789abcdef" * 50_000)
  d.go("#{top}/from")
  d.fmgr_copy_file(d.pick("big"))
  d.go("#{top}/to")
  d.fmgr_paste_file
  d.tick_file_copy
  check "one slice is not all of it", d.instance_variable_get(:@fcopy_active), true
  check "one slice is some of it", d.instance_variable_get(:@fcopy_bytes).between?(1, 799_999), true
  d.go(src)
  d.file_manager_selected = d.pick("lib")
  d.fmgr_copy_file(d.pick("a.rb"))
  d.notices.clear
  d.fmgr_paste_file
  check "a second paste meanwhile", d.notices.size, 1
  d.run
  check "the big one is whole", FileUtils.identical?("#{big}/data", "#{top}/to/big/data"), true
  check "the shown folder is the user's", d.file_manager_dir, src
  check "and the selection", d.file_manager_selected, d.pick("lib")
end

puts $failed == 0 ? "file_copy: ok" : "file_copy: #{$failed} failed"
exit($failed == 0 ? 0 : 1)
