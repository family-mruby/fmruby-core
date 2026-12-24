#!/usr/bin/env ruby
# Host tests for the core methods the app VM got from the editor's type list
# (doc/ai_app_dev D2c): lib/gems/picoruby-fmrb-core-ext (Integer#[],
# Module#name, Kernel#proc and relinquish), GC.reset_stat, and Integer#round
# to negative digits and String#sub, #gsub with multi-byte text
# (lib/upstream/patch/mruby). Array#count,
# Hash#key / merge! / to_h and nil.to_i / to_f / to_h come from mruby's
# enum-ext, hash-ext and object-ext now, as in the firmware
# (doc/picoruby_sync/report/y5b.md); the same checks run against them.
#
# A small host mruby is built from the picoruby submodule's mruby with the
# diffs of lib/upstream/patch/mruby to mruby's core applied, as the
# firmware's setup applies them, and check.rb runs in it. The tree is copied to tmp/core_ext/src
# first, so the submodule is not written to (mruby's build puts links into
# its own bin/); a file is copied only when it changed, so a second run only
# relinks. mruby-task is left out (its ports are the firmware's); relinquish
# without a Task class returns true, and its Task.pass half is checked in the
# native program (doc/ai_app_dev/report/d2c.md).
#
#   ruby test/core_ext/run.rb        (or: rake core_ext:test)

require "fileutils"
require "open3"
require "rbconfig"

ROOT = File.expand_path("../..", __dir__)
MRUBY = File.join(ROOT, "components/picoruby-esp32/picoruby/mrbgems/picoruby-mruby/lib/mruby")
PATCHES = %w[mruby-core mruby-presym mruby-string-sub].map { |p| File.join(ROOT, "lib/upstream/patch/mruby/#{p}.patch") }
WORK = File.join(ROOT, "tmp/core_ext")
SRC = File.join(WORK, "src")
BUILD = File.join(WORK, "build")
EXT_GEMS = %w[mruby-array-ext mruby-enum-ext mruby-hash-ext mruby-object-ext].freeze
TREE = (%w[Rakefile lib include src mrblib tasks tools
           mrbgems/mruby-compiler mrbgems/mruby-bin-mrbc mrbgems/mruby-bin-mruby] +
        EXT_GEMS.map { |g| "mrbgems/#{g}" }).freeze

abort "core_ext: no mruby at #{MRUBY} (git submodule update --init --recursive)" unless File.directory?(MRUBY)

# Copy src into dst where the content differs; the rest keeps its mtime.
def sync(src, dst)
  if File.directory?(src)
    Dir.children(src).each { |e| sync(File.join(src, e), File.join(dst, e)) }
  elsif !File.exist?(dst) || !FileUtils.compare_file(src, dst)
    FileUtils.mkdir_p(File.dirname(dst))
    FileUtils.cp(src, dst)
  end
end

TREE.each { |e| sync(File.join(MRUBY, e), File.join(SRC, e)) }
# The copy has the diffs already when the submodule was set up (rake setup);
# otherwise (a fresh checkout, CI) they are applied to the copy here. SRC is
# inside this repository, so git apply is told where it is from the top.
src_prefix = IO.popen(["git", "-C", SRC, "rev-parse", "--show-prefix"], err: File::NULL, &:read).strip.chomp("/")
dir_opt = src_prefix.empty? ? [] : ["--directory=#{src_prefix}"]
PATCHES.each do |patch|
  apply = ->(*a) { system("git", "apply", *dir_opt, *a, patch, chdir: SRC, out: File::NULL, err: File::NULL) }
  next if apply.call("--reverse", "--check")
  apply.call or abort "core_ext: #{patch} does not apply to #{SRC}"
end

config = File.join(WORK, "config.rb")
conf_text = <<~CONF
  MRuby::Build.new do |conf|
    conf.toolchain :gcc
    conf.build_dir = #{BUILD.dump}
    # The app VM's layout (lib/upstream/family_mruby_*.rb)
    conf.cc.defines << 'MRB_INT64' << 'MRB_UTF8_STRING' << 'MRB_NO_BOXING'
    conf.gem core: 'mruby-compiler'
    conf.gem core: 'mruby-bin-mruby'
    #{EXT_GEMS.map { |g| "conf.gem core: '#{g}'" }.join("\n    ")}
    conf.gem gemdir: #{File.join(ROOT, "lib/gems/picoruby-fmrb-core-ext").dump}
  end
CONF
# Rewritten only when it changes: a new mtime rebuilds everything.
File.write(config, conf_text) unless File.exist?(config) && File.read(config) == conf_text

out, status = Open3.capture2e({ "MRUBY_CONFIG" => config }, "rake", "-j8", "all", chdir: SRC)
unless status.success?
  puts out.lines.last(30).join
  abort "core_ext: the host mruby did not build"
end

out, status = Open3.capture2e(File.join(BUILD, "bin/mruby"), File.join(__dir__, "check.rb"))
puts out
exit(status.success? ? 0 : 1)
