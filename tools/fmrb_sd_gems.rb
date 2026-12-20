#!/usr/bin/env ruby
# frozen_string_literal: true

# Puts the real rack, Sinatra and what they need where the boards' VM finds
# Ruby gems (doc/rack_server, N3). They are never in the storage image.
#
#   ruby tools/fmrb_sd_gems.rb install DIR [--gems sinatra,...] [--vm-path PATH] [--mrb]
#   ruby tools/fmrb_sd_gems.rb list DIR
#   ruby tools/fmrb_sd_gems.rb catalog OUT [--gems sinatra,...] [--vm-path PATH] [--mrb]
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
#                 is the right one only under that root)}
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
# first). mrbc keeps the name it was given as the file's name (__FILE__,
# require_relative), so it runs where the card's path is the real one: in a
# container with DIR mounted at --vm-path (docker; MRBC= the mrbc of the
# boards' VM, by default the one the picoruby build made).
#
# catalog writes a list the boards' installer reads (the store and the
# shell's gem command, doc/rack_server N4) into OUT: the gems as above under
# OUT/gems/, and OUT/registry.tsv naming them, the same file the app store
# reads for apps. Serve OUT over HTTP and add its URL to the store's lists
# (or /home/appstore_sources.txt). Its records, after the format line "1":
#
#   G <TAB> name <TAB> version <TAB> licenses <TAB> needs <TAB> base <TAB> sha256 <TAB> mrb_root
#   H <TAB> path <TAB> size <TAB> sha256        a file of the gem above it
#
# licenses and needs are comma-separated; base is the gem's folder under OUT
# (gems/NAME-VERSION/); sha256 is that of the .gem; each H line is a file
# under base with its own sha256, gem.json last. A store that predates them
# skips both kinds of record, as it skips any it does not know.
require "json"
require "digest"
require "fileutils"
require "optparse"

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

  def install(top, names, mrb: false, vm_path: VM_PATH)
    g = gems_lib
    all = g.closure(names)
    done = []
    all.each do |name|
      e = g.entry(name)
      dir = File.join(top, g.full_name(name))
      man = File.join(dir, MANIFEST)
      old = File.file?(man) ? JSON.parse(File.read(man)) : {}
      if old["sha256"] == e["sha256"] && old.key?("lib_files") &&
         (mrb ? old["mrb_root"] == vm_path : !old.key?("mrb_root"))
        puts "fmrb_sd_gems: #{g.full_name(name)} is there"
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
      compile(top, vm_path, files.map { |rel, _| "#{g.full_name(name)}/#{rel}" }) if mrb
      manifest = {
        "name" => name, "version" => e["version"], "sha256" => e["sha256"],
        "licenses" => e["licenses"], "license_files" => e["license_files"].map { |f| File.basename(f) },
        "needs" => Array(e["needs"]), "source" => e["url"] || "https://rubygems.org/gems/#{name}",
        "lib_files" => files.map { |rel, _| rel.delete_prefix("lib/") }
      }
      manifest["mrb_root"] = vm_path if mrb
      File.write(man, JSON.pretty_generate(manifest) + "\n")
      bytes = files.sum { |_, abs| File.size(abs) }
      puts "fmrb_sd_gems: #{g.full_name(name)} -> #{dir} (#{files.size} files, #{bytes} bytes#{mrb ? ', with .mrb' : ''})"
      done << name
    end
    puts "fmrb_sd_gems: #{all.size} gems (#{done.size} put there)"
    all
  end

  # The gems (and their needs) under out/gems/ and the list of them in
  # out/registry.tsv
  def catalog(out, names, mrb: false, vm_path: VM_PATH)
    top = File.join(out, "gems")
    FileUtils.mkdir_p(top)
    all = install(top, names, mrb: mrb, vm_path: vm_path)
    g = gems_lib
    lines = ["1"]
    total = 0
    count = 0
    all.each do |name|
      full = g.full_name(name)
      dir = File.join(top, full)
      man = JSON.parse(File.read(File.join(dir, MANIFEST)))
      fields = [name, man["version"], man["licenses"].join(","), man["needs"].join(","),
                "gems/#{full}/", man["sha256"], man["mrb_root"].to_s]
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

  # mrbc -g on each file, as the VM sees it (/mnt/sd/lib/ruby/gems/...)
  def compile(top, vm_path, rels)
    mrbc = File.expand_path(ENV["MRBC"] || File.join(CORE, "components", "picoruby-esp32", "picoruby", "build", "mrbc", "default", "bin", "mrbc"))
    abort "fmrb_sd_gems: no mrbc at #{mrbc} (build the firmware or the simulation first, or MRBC=)" unless File.executable?(mrbc)
    image = ENV["FMRB_SD_GEMS_IMAGE"] || "debian:bookworm-slim"
    script = rels.select { |r| r.end_with?(".rb") }
                 .map { |r| "/mrbc -g -o #{vm_path}/#{r.sub(/\.rb\z/, '.mrb')} #{vm_path}/#{r} || exit 1" }.join("\n")
    IO.popen(["docker", "run", "--rm", "-i", "-u", "#{Process.uid}:#{Process.gid}",
              "-v", "#{File.expand_path(top)}:#{vm_path}", "-v", "#{mrbc}:/mrbc:ro", image, "sh", "-e"], "w") do |io|
      io.write(script)
    end
    abort "fmrb_sd_gems: mrbc failed" unless $?.success?
  end

  def list(top)
    mans = Dir.glob(File.join(top, "*", MANIFEST)).sort
    abort "fmrb_sd_gems: no gems in #{top}" if mans.empty?
    mans.each do |m|
      j = JSON.parse(File.read(m))
      mrb = Dir.glob("lib/**/*.mrb", base: File.dirname(m)).any?
      puts "#{j['name']} #{j['version']} #{j['licenses'].join('/')}#{mrb ? ' (.mrb)' : ''}"
    end
  end
end

if $PROGRAM_NAME == __FILE__
  names = %w[sinatra]
  mrb = false
  vm_path = FmrbSdGems::VM_PATH
  op = OptionParser.new do |o|
    o.banner = "usage: fmrb_sd_gems.rb install DIR [--gems a,b] [--vm-path PATH] [--mrb] | list DIR | catalog OUT [--gems a,b] [--mrb]"
    o.on("--gems LIST", "gems of fmruby-web's web/gems.json (default sinatra)") { |v| names = v.split(",") }
    o.on("--vm-path PATH", "DIR as the board sees it (default #{FmrbSdGems::VM_PATH})") { |v| vm_path = v }
    o.on("--mrb", "compile each file to .mrb too (docker)") { mrb = true }
  end
  op.parse!
  cmd, dir = ARGV
  abort op.banner unless dir
  case cmd
  when "install" then FmrbSdGems.install(dir, names, mrb: mrb, vm_path: vm_path)
  when "list" then FmrbSdGems.list(dir)
  when "catalog" then FmrbSdGems.catalog(dir, names, mrb: mrb, vm_path: vm_path)
  else abort op.banner
  end
end
