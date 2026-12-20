# Family mruby Shared Constants Module
# This module provides common constants used across FmrbKernel and FmrbApp

module FmrbConst
  # Constants are defined in C layer (ports/esp32/const.c)
  # This file is a placeholder for future Ruby-level helpers if needed
end

# Default load path for require
$LOAD_PATH = ["/lib"]

# Ruby gems put on the board (rack, Sinatra and what they need:
# doc/rack_server N3), under one of these roots, first found first: the SD
# card's /mnt/sd/lib/ruby/gems, then /home/lib/ruby/gems in the board's own
# storage. A root that is not there is passed over. One directory a gem,
# NAME-VERSION, with its lib/ and gem.json (tools/fmrb_sd_gems.rb writes
# them; an installer on the board may too). The first require that the load
# path does not answer looks there (picoruby-require asks
# __require_more_paths then, and only then: a require that succeeds runs as
# before): the lib/ of each gem (the newest version of a name, the first
# root's when two have it) goes on the load path, as CRuby's rubygems
# activates a gem, and the require is tried once more. An app that requires
# nothing from there never reads them.
module Kernel
  def __require_more_paths(name)
    return false if $__fmrb_gem_libs || name.start_with?("/") || name.start_with?(".")
    best = {}
    ["/mnt/sd/lib/ruby/gems", "/home/lib/ruby/gems"].each do |top|
      next unless File.directory?(top)
      Dir.children(top).each do |d|
        i = d.rindex("-")
        next unless i && i > 0 && File.file?("#{top}/#{d}/gem.json")
        ver = d[(i + 1)..].split(".").map(&:to_i)
        n = d[0, i]
        best[n] = [ver, "#{top}/#{d}/lib"] if best[n].nil? || (best[n][0] <=> ver) < 0
      end
    end
    $__fmrb_gem_libs = best.keys.sort.map { |n| best[n][1] }
    return false if $__fmrb_gem_libs.empty?
    $LOAD_PATH.concat($__fmrb_gem_libs)
    # The gems are CRuby's: what they need of the VM (picoruby-cruby-compat,
    # Regexp; lazy gems) is set up before the first of them loads, on the
    # builds that have it (const_defined? sets a lazy gem's name up, and
    # says false where the build has no such gem)
    Object.const_defined?(:CRubyCompat)
    true
  end
end
