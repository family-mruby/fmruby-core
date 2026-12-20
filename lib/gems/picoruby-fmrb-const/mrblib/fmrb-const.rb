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
#
# The search of the load path asks __require_file? for each place and
# extension. On an SD card each File.file? costs some milliseconds, and the
# gems' libs times two extensions made it most of a Sinatra require
# (doc/rack_server N5). A gem.json that lists its lib/ (lib_files: the .rb
# files, relative to lib/) answers for that lib without the file system:
# a .rb is there when it is listed; a .mrb only when gem.json's mrb_root is
# the root the gem is in (the .mrb files were made for that place), its
# mrb_rite is this VM's bytecode version (RITE_VERSION without "RITE": a
# .mrb of another version stops the require, and one left from before the
# firmware changed it must not be read; doc/rack_server N6b) and the .rb of
# the same name is listed, and then the .mrb itself is looked at
# once and the answer kept (a missing one falls back to the .rb, as the
# search did). A gem.json
# without lib_files, and every other place, asks the file system as before.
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
        best[n] = [ver, top, d] if best[n].nil? || (best[n][0] <=> ver) < 0
      end
    end
    names = best.keys.sort
    $__fmrb_gem_libs = []
    index = []
    i = 0
    while i < names.size
      b = best[names[i]]
      i += 1
      lib = "#{b[1]}/#{b[2]}/lib"
      $__fmrb_gem_libs << lib
      e = __fmrb_gem_lib_index(b[1], "#{b[1]}/#{b[2]}/gem.json")
      index << ["#{lib}/", e[0], e[1]] if e
    end
    return false if $__fmrb_gem_libs.empty?
    $__fmrb_gem_index = index unless index.empty?
    $LOAD_PATH.concat($__fmrb_gem_libs)
    # The gems are CRuby's: what they need of the VM (picoruby-cruby-compat,
    # Regexp; lazy gems) is set up before the first of them loads, on the
    # builds that have it (const_defined? sets a lazy gem's name up, and
    # says false where the build has no such gem)
    Object.const_defined?(:CRubyCompat)
    true
  end

  # [use .mrb, {"a/b.rb" => true, ...}] from a gem.json's lib_files,
  # mrb_root and mrb_rite, or nil when it has no lib_files (or one it cannot read). Read
  # by hand: a JSON parse is slow on a board, and the build may not have one.
  def __fmrb_gem_lib_index(top, json)
    text = File.read(json).to_s
    k = text.index("\"lib_files\"")
    return nil unless k
    a = text.index("[", k)
    b = a ? text.index("]", a) : nil
    return nil unless a && b
    body = text[a + 1, b - a - 1].to_s
    # an escaped character in a name: leave this gem to the file system
    return nil if body.index("\\")
    files = {}
    parts = body.split(",")
    j = 0
    while j < parts.size
      s = parts[j].strip
      j += 1
      next if s.empty?
      return nil unless s.length >= 2 && s.start_with?("\"") && s.end_with?("\"")
      files[s[1, s.length - 2]] = true
    end
    rite = Object.const_defined?(:RITE_VERSION) ? RITE_VERSION.to_s : ""
    use = __fmrb_gem_json_str(text, "mrb_root") == top &&
          rite.length > 4 && "RITE#{__fmrb_gem_json_str(text, "mrb_rite")}" == rite
    [use, files]
  rescue StandardError
    nil
  end

  # The string value of key in a gem.json's text, or nil
  def __fmrb_gem_json_str(text, key)
    k = text.index("\"#{key}\"")
    return nil unless k
    a = text.index("\"", text.index(":", k).to_i + 1)
    b = a ? text.index("\"", a + 1) : nil
    a && b ? text[a + 1, b - a - 1] : nil
  end

  # A .mrb of a listed .rb is looked at once; what was seen is kept in the
  # gem's list (a require of a file already loaded searches again, and the
  # load asks once more for the file the search found)
  def __fmrb_gem_mrb?(e, rel, path)
    return false unless e[1]
    seen = e[2][rel]
    return seen unless seen.nil?
    return false unless e[2]["#{rel[0, rel.length - 4]}.rb"] == true
    e[2][rel] = File.file?(path)
  end

  def __require_file?(path)
    index = $__fmrb_gem_index
    return File.file?(path) unless index
    i = 0
    while i < index.size
      e = index[i]
      i += 1
      next unless path.start_with?(e[0])
      rel = path[e[0].length, path.length - e[0].length].to_s
      return e[2][rel] == true if rel.end_with?(".rb")
      return __fmrb_gem_mrb?(e, rel, path) if rel.end_with?(".mrb")
      return File.file?(path)
    end
    File.file?(path)
  end
end
