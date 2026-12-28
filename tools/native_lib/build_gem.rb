#!/usr/bin/env ruby
# Makes a gem with a C library in it, ready to copy to the board's gems
# (doc/native_lib/plan.md): NAME-VERSION/ with lib/, native/<cpu>.fnl, the
# library's license and gem.json (the form tools/fmrb_sd_gems.rb writes).
#
#   ruby tools/native_lib/build_gem.rb DIR [--cpu CPU]... [--out DIR]
#
# DIR has native.rb (what it is made from), the wrapper's C and lib/. All CPUs
# unless --cpu says which. What it fetches is kept in tmp/native_lib/fetched
# and is checked each time.
require "digest"
require "fileutils"
require "json"
require "net/http"
require_relative "fnl"

module NativeGem
  ROOT = Fnl::ROOT
  WORK = "#{ROOT}/tmp/native_lib"

  module_function

  def fetch(name, spec)
    dir = "#{WORK}/fetched/#{name}"
    spec[:files].each do |path, sha|
      file = "#{dir}/#{path}"
      unless File.file?(file) && Digest::SHA256.file(file).hexdigest == sha
        res = Net::HTTP.get_response(URI(spec[:url] + path))
        raise Fnl::Error, "could not fetch #{path} (#{res.code})" unless res.is_a?(Net::HTTPSuccess)
        got = Digest::SHA256.hexdigest(res.body)
        raise Fnl::Error, "#{path} is not the file it was: sha256 #{got}" unless got == sha
        FileUtils.mkdir_p(File.dirname(file))
        File.binwrite(file, res.body)
      end
    end
    dir
  end

  def build(dir, cpus: Fnl::CPUS.keys, out: "#{WORK}/gems")
    spec = eval(File.read("#{dir}/native.rb"), TOPLEVEL_BINDING.dup, "#{dir}/native.rb")
    fetched = spec[:fetch] && fetch(spec[:name], spec[:fetch])
    path = ->(f) { f.start_with?("fetched/") ? "#{fetched}/#{f.delete_prefix("fetched/")}" : "#{dir}/#{f}" }
    top = "#{out}/#{spec[:name]}-#{spec[:version]}"
    FileUtils.rm_rf(top)
    FileUtils.mkdir_p("#{top}/native")
    FileUtils.cp_r("#{dir}/lib", top)
    FileUtils.cp(path.(spec[:license_file]), "#{top}/LICENSE") if spec[:license_file]
    digest = Digest::SHA256.new
    cpus.each do |cpu|
      r = Fnl.build(cpu, spec[:sources].map(&path), "#{top}/native/#{cpu}.fnl", defines: spec[:defines] || [], stack: spec[:stack])
      digest << File.binread("#{top}/native/#{cpu}.fnl")
      puts "#{spec[:name]} #{cpu}: #{r[:bytes]} bytes (code #{r[:text]}, constants #{r[:image] - r[:text]}, " \
           "#{r[:relocs]} addresses), stack #{r[:stack]}"
    end
    libs = Dir.chdir("#{top}/lib") { Dir["**/*.rb"].sort }
    libs.each { |f| digest << File.binread("#{top}/lib/#{f}") }
    manifest = { name: spec[:name], version: spec[:version], sha256: digest.hexdigest, licenses: [spec[:license]].compact,
                 license_files: spec[:license_file] ? ["LICENSE"] : [], needs: [], source: spec[:source], lib_files: libs }
    File.write("#{top}/gem.json", JSON.pretty_generate(manifest.compact) + "\n")
    top
  end

  def main(argv)
    cpus = []
    opts = {}
    dir = nil
    while (a = argv.shift)
      case a
      when "--cpu" then cpus << argv.shift
      when "--out" then opts[:out] = File.expand_path(argv.shift)
      when /\A-/ then abort "build_gem: unknown option #{a}"
      else dir = File.expand_path(a)
      end
    end
    abort "usage: build_gem.rb DIR [--cpu CPU]... [--out DIR]" unless dir && File.file?("#{dir}/native.rb")
    opts[:cpus] = cpus unless cpus.empty?
    puts build(dir, **opts)
  rescue Fnl::Error => e
    abort "build_gem: #{e.message}"
  end
end

NativeGem.main(ARGV.dup) if $PROGRAM_NAME == __FILE__
