#!/usr/bin/env ruby
# frozen_string_literal: true

# Puts the real rack, Sinatra and what they need where the boards' VM finds
# Ruby gems (doc/rack_server, N3). They are never in the storage image.
#
#   ruby tools/fmrb_sd_gems.rb install DIR [--gems sinatra,...] [--vm-path PATH] [--mrb]
#   ruby tools/fmrb_sd_gems.rb list DIR
#   ruby tools/fmrb_sd_gems.rb catalog OUT [--gems sinatra,...] [--native DIR]... [--vm-path PATH] [--mrb] [--no-tsv]
#
# DIR is the gems' root as this PC sees it: lib/ruby/gems on a card mounted
# here, a directory sent to the board later (ruby ../tools/fmrb_rd_fs.rb
# <IP>, push), or flash/mnt/sd/lib/ruby/gems for the simulation and the
# native program (git leaves flash/mnt/sd out). --vm-path is the same root
# as the board sees it (default /mnt/sd/lib/ruby/gems, the SD card's; the
# board's own storage is /home/lib/ruby/gems): only --mrb needs it.
#
# The roots the VM searches, first found first (picoruby-fmrb-const), a root
# that is not there passed over: /mnt/sd/lib/ruby/gems, /home/lib/ruby/gems.
# The layout under a root (this tool is one writer of it, an installer on
# the board may be another):
#
#   ROOT/NAME-VERSION/
#     gem.json   {"name", "version", "sha256" (of the .gem or archive),
#                 "licenses", "license_files", "needs" (names), "source",
#                 "lib_files" (the .rb files under lib/, relative to it,
#                 so that nothing has to walk lib/ to know them),
#                 "mrb_root" (with --mrb: the root the .mrb beside each of
#                 them were compiled for; a .mrb names its own path, so it
#                 is the right one only under that root),
#                 "mrb_rite" (with --mrb: the bytecode version of those
#                 .mrb, the 4 characters after "RITE" at the head of each;
#                 require uses them only when the VM's RITE_VERSION says the
#                 same, so a board whose firmware changed it reads the .rb)}
#     lib/       the gem's lib/ as it is (the files require finds)
#     ...        the gem's licence files, by their own names
#
# A require that the system's /lib does not answer puts the lib/ of each
# gem there (the newest version of a name) on the load path. A gem already
# there with the same sha256 is left as it is; another version is added
# beside it; gems this tool did not name are not touched.
#
# What is put there is pinned in fmruby-web's web/gems.json (a version and
# the sha256 of each .gem, the licences checked) and fetched by its
# web/gems.rb, the same files the browser's sites carry: FMRB_WEB_DIR= the
# fmruby-web checkout, by default beside this one. --gems names the ones
# wanted (their needs come with them; default sinatra, which brings rack and
# the rest).
#
# --mrb also compiles each file to .mrb beside it (require finds the .mrb
# first, when gem.json's mrb_root and mrb_rite are the board's). mrbc keeps the name it was given as the file's name (__FILE__,
# require_relative), so it runs where the card's path is the real one: in a
# container with DIR mounted at --vm-path (docker; MRBC= the mrbc of the
# boards' VM, by default the one the picoruby build made).
#
# catalog writes a list the boards' installer reads (the store and the
# shell's gem command, doc/rack_server N4) into OUT: the gems under
# OUT/gems/, and OUT/registry.tsv naming them, the same file the app store
# reads for apps. Serve OUT over HTTP and add its URL to the store's lists
# (or /home/appstore_sources.txt). A gem there is laid out as above, but its
# .mrb are not beside the .rb: they are a set for each bytecode version,
#
#   OUT/gems/NAME-VERSION/mrb/RRRR/lib/...   (RRRR: the version, "0400")
#
# so that one list serves boards of more than one mruby version. A catalog
# run adds the set of this mrbc's version and keeps the others already
# there (made by an mrbc of another version) while the gem is the same. The
# installer takes the set of the board's version, puts it in lib/ and writes
# that version into gem.json (mrb_rite); a board without its set gets the
# .rb only. --no-tsv leaves registry.tsv to another writer (the official
# list, family-mruby-apps, makes its own from gems/: rake registry). The
# records, after the format line "1":
#
#   G <TAB> name <TAB> version <TAB> licenses <TAB> needs <TAB> base <TAB> sha256 <TAB> mrb_root <TAB> mrb_rites
#   H <TAB> path <TAB> size <TAB> sha256        a file of the gem above it
#
# licenses, needs and mrb_rites (the versions of the sets) are
# comma-separated; base is the gem's folder under OUT (gems/NAME-VERSION/);
# sha256 is that of the .gem; each H line is a file under base with its own
# sha256, gem.json last. A store that predates them skips both kinds of
# record, as it skips any it does not know; an installer that predates
# mrb_rites reads the fields before it and, as it never takes a file under
# mrb/ for lib/, leaves the sets out of require's way.
require "json"
require "digest"
require "fileutils"
require "optparse"
require "tmpdir"

module FmrbSdGems
  CORE = File.expand_path("..", __dir__)
  VM_PATH = "/mnt/sd/lib/ruby/gems"
  MANIFEST = "gem.json"

  module_function

  def web_dir
    d = File.expand_path(ENV["FMRB_WEB_DIR"] || File.join(CORE, "..", "fmruby-web"))
    unless File.file?(File.join(d, "web", "gems.rb"))
      abort "fmrb_sd_gems: no fmruby-web checkout at #{d} (FMRB_WEB_DIR= names one)"
    end
    d
  end

  def gems_lib
    require File.join(web_dir, "web", "gems.rb")
    FmrbGems
  end

  # layout :beside puts each .mrb beside its .rb and says its version in
  # gem.json (a root the VM reads); :sets puts them in mrb/RRRR/ (a list,
  # catalog)
  def install(top, names, mrb: false, vm_path: VM_PATH, layout: :beside)
    g = gems_lib
    all = g.closure(names)
    rite = mrb ? mrbc_rite : nil
    done = []
    all.each do |name|
      e = g.entry(name)
      full = g.full_name(name)
      dir = File.join(top, full)
      man = File.join(dir, MANIFEST)
      old = File.file?(man) ? JSON.parse(File.read(man)) : {}
      same = old["sha256"] == e["sha256"] && old.key?("lib_files") &&
             (mrb ? old["mrb_root"] == vm_path : !old.key?("mrb_root"))
      if same && layout == :sets
        if mrb && !File.directory?(File.join(dir, "mrb", rite))
          compile(top, vm_path, rel_rbs(full, old["lib_files"]), rite, File.join(full, "mrb", rite))
          puts "fmrb_sd_gems: #{full}: the .mrb of version #{rite} added"
          done << name
        else
          puts "fmrb_sd_gems: #{full} is there"
        end
        next
      end
      if same && (!mrb || old["mrb_rite"] == rite)
        puts "fmrb_sd_gems: #{full} is there"
        next
      end
      FileUtils.rm_rf(dir)
      files = g.lib_files(name)
      files.each do |rel, abs|
        path = File.join(dir, rel)
        FileUtils.mkdir_p(File.dirname(path))
        FileUtils.cp(abs, path)
      end
      src = g.dir(name)
      e["license_files"].each { |f| FileUtils.cp(File.join(src, f), File.join(dir, File.basename(f))) }
      libs = files.map { |rel, _| rel.delete_prefix("lib/") }
      if mrb
        compile(top, vm_path, rel_rbs(full, libs), rite, layout == :sets ? File.join(full, "mrb", rite) : full)
      end
      manifest = {
        "name" => name, "version" => e["version"], "sha256" => e["sha256"],
        "licenses" => e["licenses"], "license_files" => e["license_files"].map { |f| File.basename(f) },
        "needs" => Array(e["needs"]), "source" => e["url"] || "https://rubygems.org/gems/#{name}",
        "lib_files" => libs
      }
      manifest["mrb_root"] = vm_path if mrb
      manifest["mrb_rite"] = rite if mrb && layout == :beside
      File.write(man, JSON.pretty_generate(manifest) + "\n")
      bytes = files.sum { |_, abs| File.size(abs) }
      puts "fmrb_sd_gems: #{full} -> #{dir} (#{files.size} files, #{bytes} bytes#{mrb ? ", with .mrb (#{rite})" : ''})"
      done << name
    end
    puts "fmrb_sd_gems: #{all.size} gems (#{done.size} put there)"
    all
  end

  # "NAME-VERSION/lib/a/b.rb" of each lib file
  def rel_rbs(full, libs)
    libs.select { |r| r.end_with?(".rb") }.map { |r| "#{full}/lib/#{r}" }
  end

  # The versions of the .mrb sets a gem's folder in a catalog has
  def rites_of(dir)
    m = File.join(dir, "mrb")
    return [] unless File.directory?(m)
    Dir.children(m).select { |v| v.match?(/\A[0-9]{4}\z/) && File.directory?(File.join(m, v)) }.sort
  end

  # A gem with a C library, as tools/native_lib/build_gem.rb leaves it (its
  # .rb only: no .mrb are made for it): copied under top. Its name.
  def add_native(top, dir)
    man = File.join(dir, MANIFEST)
    abort "fmrb_sd_gems: no #{MANIFEST} in #{dir} (rake native_lib:gem makes the gem)" unless File.file?(man)
    j = JSON.parse(File.read(man))
    cpus = Dir.glob("native/*.fnl", base: dir).map { |f| File.basename(f, ".fnl") }.sort
    abort "fmrb_sd_gems: no native/*.fnl in #{dir}" if cpus.empty?
    full = "#{j['name']}-#{j['version']}"
    to = File.join(top, full)
    unless File.expand_path(to) == File.expand_path(dir)
      FileUtils.rm_rf(to)
      FileUtils.cp_r(dir, to)
    end
    puts "fmrb_sd_gems: #{full} -> #{to} (machine code for #{cpus.join(', ')})"
    full
  end

  # The gems (and their needs) under out/gems/ and the list of them in
  # out/registry.tsv
  def catalog(out, names, native: [], mrb: false, vm_path: VM_PATH, tsv: true)
    top = File.join(out, "gems")
    FileUtils.mkdir_p(top)
    all = []
    unless names.empty?
      g = gems_lib
      all = install(top, names, mrb: mrb, vm_path: vm_path, layout: :sets).map { |n| g.full_name(n) }
    end
    all += native.map { |d| add_native(top, d) }
    return all unless tsv
    lines = ["1"]
    total = 0
    count = 0
    all.each do |full|
      dir = File.join(top, full)
      man = JSON.parse(File.read(File.join(dir, MANIFEST)))
      name = man["name"]
      fields = [name, man["version"], man["licenses"].join(","), man["needs"].join(","),
                "gems/#{full}/", man["sha256"], man["mrb_root"].to_s, rites_of(dir).join(",")]
      bad = fields.find { |f| f.include?("\t") || f.include?("\n") }
      abort "fmrb_sd_gems: #{name}: a tab or a line break in #{bad.inspect}" if bad
      lines << (["G"] + fields).join("\t")
      rels = Dir.glob("**/*", base: dir).select { |r| File.file?(File.join(dir, r)) }.sort
      rels = (rels - [MANIFEST]) + [MANIFEST]
      rels.each do |rel|
        abort "fmrb_sd_gems: #{full}/#{rel}: a tab in the name" if rel.include?("\t")
        body = File.binread(File.join(dir, rel))
        lines << ["H", rel, body.bytesize, Digest::SHA256.hexdigest(body)].join("\t")
        total += body.bytesize
        count += 1
      end
    end
    File.write(File.join(out, "registry.tsv"), lines.join("\n") + "\n")
    puts "fmrb_sd_gems: #{out}/registry.tsv lists #{all.size} gems (#{count} files, #{total} bytes)"
  end

  def mrbc_path
    mrbc = File.expand_path(ENV["MRBC"] || File.join(CORE, "components", "picoruby-esp32", "picoruby", "build", "mrbc", "default", "bin", "mrbc"))
    abort "fmrb_sd_gems: no mrbc at #{mrbc} (build the firmware or the simulation first, or MRBC=)" unless File.executable?(mrbc)
    mrbc
  end

  # The bytecode version mrbc writes ("0400"): the 4 characters after
  # "RITE" at the head of a .mrb, read off one it makes here
  def mrbc_rite
    @mrbc_rite ||= Dir.mktmpdir("fmrb_sd_gems") do |t|
      File.write(File.join(t, "a.rb"), "nil\n")
      ok = system(mrbc_path, "-o", File.join(t, "a.mrb"), File.join(t, "a.rb"))
      head = ok ? File.binread(File.join(t, "a.mrb"), 8).to_s : ""
      abort "fmrb_sd_gems: #{mrbc_path} did not make a .mrb here" unless head.match?(/\ARITE[0-9]{4}\z/)
      head[4, 4]
    end
  end

  # mrbc -g on each file (rels: NAME-VERSION/lib/... .rb), as the VM sees it
  # (/mnt/sd/lib/ruby/gems/...), each .mrb written under top/into with the
  # path it has under NAME-VERSION/
  def compile(top, vm_path, rels, rite, into)
    mrbc = mrbc_path
    image = ENV["FMRB_SD_GEMS_IMAGE"] || "debian:bookworm-slim"
    outs = rels.map do |r|
      full, rest = r.split("/", 2)
      "#{into}/#{rest.sub(/\.rb\z/, '.mrb')}".tap { |o| raise "#{r}: not under #{into}" unless o.start_with?("#{full}/") }
    end
    outs.each { |o| FileUtils.mkdir_p(File.dirname(File.join(top, o))) }
    script = rels.zip(outs).map { |r, o| "/mrbc -g -o #{vm_path}/#{o} #{vm_path}/#{r} || exit 1" }.join("\n")
    IO.popen(["docker", "run", "--rm", "-i", "-u", "#{Process.uid}:#{Process.gid}",
              "-v", "#{File.expand_path(top)}:#{vm_path}", "-v", "#{mrbc}:/mrbc:ro", image, "sh", "-e"], "w") do |io|
      io.write(script)
    end
    abort "fmrb_sd_gems: mrbc failed" unless $?.success?
    outs.each do |o|
      head = File.binread(File.join(top, o), 8).to_s
      abort "fmrb_sd_gems: #{o} begins #{head.inspect}, not RITE#{rite}" unless head == "RITE#{rite}"
    end
  end

  def list(top)
    mans = Dir.glob(File.join(top, "*", MANIFEST)).sort
    abort "fmrb_sd_gems: no gems in #{top}" if mans.empty?
    mans.each do |m|
      j = JSON.parse(File.read(m))
      d = File.dirname(m)
      sets = rites_of(d)
      mrb = if !sets.empty? then " (.mrb #{sets.join(',')})"
            elsif Dir.glob("lib/**/*.mrb", base: d).any? then " (.mrb #{j['mrb_rite'] || '?'})"
            else ""
            end
      puts "#{j['name']} #{j['version']} #{j['licenses'].join('/')}#{mrb}"
    end
  end
end

if $PROGRAM_NAME == __FILE__
  names = nil
  native = []
  mrb = false
  tsv = true
  vm_path = FmrbSdGems::VM_PATH
  op = OptionParser.new do |o|
    o.banner = "usage: fmrb_sd_gems.rb install DIR [--gems a,b] [--vm-path PATH] [--mrb] | list DIR | catalog OUT [--gems a,b] [--native DIR]... [--mrb] [--no-tsv]"
    o.on("--gems LIST", "gems of fmruby-web's web/gems.json (default sinatra; none with --native)") { |v| names = v.split(",") }
    o.on("--native DIR", "catalog: a gem with a C library, as rake native_lib:gem leaves it (more than once for more)") { |v| native << v }
    o.on("--vm-path PATH", "DIR as the board sees it (default #{FmrbSdGems::VM_PATH})") { |v| vm_path = v }
    o.on("--mrb", "compile each file to .mrb too (docker)") { mrb = true }
    o.on("--no-tsv", "catalog: the gems only, no registry.tsv") { tsv = false }
  end
  op.parse!
  names ||= native.empty? ? %w[sinatra] : []
  cmd, dir = ARGV
  abort op.banner unless dir
  case cmd
  when "install" then FmrbSdGems.install(dir, names, mrb: mrb, vm_path: vm_path)
  when "list" then FmrbSdGems.list(dir)
  when "catalog" then FmrbSdGems.catalog(dir, names, native: native, mrb: mrb, vm_path: vm_path, tsv: tsv)
  else abort op.banner
  end
end
