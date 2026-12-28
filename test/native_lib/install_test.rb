# Which files of a gem with a C library an install takes: the list that
# tools/fmrb_sd_gems.rb writes, read by the board's own installer
# (main/ruby/default_app/common/fmrb_gems.rb). Run by run.rb.
require "fileutils"
require "tmpdir"

ROOT = File.expand_path("../..", __dir__)

class NativeLib
  class << self
    attr_accessor :cpu
  end
end

module Log
  def self.warn(text) = abort("native_lib: the installer warned: #{text}")
end

load "#{ROOT}/main/ruby/default_app/common/fmrb_gems.rb"

def check(name, got, want)
  abort "native_lib: #{name}: #{got.inspect}, not #{want.inspect}" unless got == want
end

Dir.mktmpdir do |t|
  gem = "#{t}/thing-1.0"
  FileUtils.mkdir_p(["#{gem}/lib", "#{gem}/native"])
  File.write("#{gem}/lib/thing.rb", "nil\n")
  %w[esp32p4 x86_64].each { |c| File.write("#{gem}/native/#{c}.fnl", c) }
  File.write("#{gem}/gem.json", '{"name": "thing", "version": "1.0", "sha256": "00", "licenses": ["ISC"], "needs": []}')
  system("ruby", "#{ROOT}/tools/fmrb_sd_gems.rb", "catalog", "#{t}/out", "--native", gem, out: File::NULL) or
    abort "native_lib: the list was not made"

  gems = []
  File.readlines("#{t}/out/registry.tsv", chomp: true).drop(1).each { |l| FmrbGems.take_record(l.split("\t"), gems, "") }
  check("the list", gems.map { |g| [g["name"], g["version"], g["base"]] }, [["thing", "1.0", "gems/thing-1.0/"]])
  paths = -> { FmrbGems.files_for(gems[0], FmrbGems::HOME_ROOT).map { |f| f["path"] } }
  { "esp32p4" => false, "x86_64" => false, "esp32s3" => true, nil => true }.each do |cpu, refused|
    NativeLib.cpu = cpu
    want = ["lib/thing.rb", "gem.json"]
    want.insert(1, "native/#{cpu}.fnl") unless refused
    check("files for #{cpu.inspect}", paths.call, want)
    check("refused on #{cpu.inspect}", FmrbGems.no_native?(gems[0]), refused)
  end
  gems[0]["files"].reject! { |f| f["path"].end_with?(".fnl") }
  check("a gem of Ruby only", FmrbGems.no_native?(gems[0]), false)
end
puts "native_lib: an install takes this CPU's file only"
