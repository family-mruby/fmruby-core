# frozen_string_literal: true
#
# Feed a registry.tsv to the list reader of a released store, to see that a
# change to the list does not break the stores already on the boards.
#
#   ruby tools/store_tsv_compat.rb [--ref 3.5.3] registry.tsv
#
# The store's whole source at that tag (main/ruby/default_app/appstore.app.rb,
# read with git show, after the parts in appstore/ beside it when the tag has
# them, as the build puts them) is loaded into this Ruby over an empty
# FmrbApp, and its own parse_tsv reads the file -- the code the boards run,
# not a copy of it.
# Each app is printed with the fields that store saw; it fails when the reader
# raises, gives up on the list (nil), or reads no apps. With --ref HEAD the
# store of the working tree's last commit reads it instead.

require "open3"

ROOT = File.expand_path("..", __dir__)
STORE = "main/ruby/default_app/appstore.app.rb"
PARTS = "main/ruby/default_app/appstore/"

ref = "3.5.3"
args = ARGV.dup
if (i = args.index("--ref"))
  ref = args[i + 1] or abort("--ref needs a tag or a commit")
  args.slice!(i, 2)
end
path = args.first or abort("usage: ruby tools/store_tsv_compat.rb [--ref 3.5.3] registry.tsv")

src, err, st = Open3.capture3("git", "-C", ROOT, "show", "#{ref}:#{STORE}")
abort("git show #{ref}:#{STORE} failed: #{err}") unless st.success?

# The store's base class on the board; parse_tsv needs nothing of it.
class FmrbApp; end
# Log.warn is what the reader calls for an app it skips.
module Log
  def self.warn(msg) = $stderr.puts("  store log: #{msg}")
  def self.info(msg) = nil
end

# The store's parts (read before the store; older stores have none),
# sorted as the build sorts them.
names, = Open3.capture3("git", "-C", ROOT, "ls-tree", "--name-only", "#{ref}:#{PARTS}")
names.split("\n").select { |n| n.end_with?(".rb") }.sort.each do |n|
  part, err, st = Open3.capture3("git", "-C", ROOT, "show", "#{ref}:#{PARTS}#{n}")
  abort("git show #{ref}:#{PARTS}#{n} failed: #{err}") unless st.success?
  Object.class_eval(part, "#{ref}:#{PARTS}#{n}")
end
Object.class_eval(src, "#{ref}:#{STORE}")
store = AppStoreApp.allocate

text = File.read(path)
apps = begin
  store.parse_tsv(text)
rescue => e
  abort("#{ref} store: parse_tsv raised #{e.class}: #{e.message}")
end
abort("#{ref} store: parse_tsv gave up on the list (nil)") if apps.nil?
abort("#{ref} store: no apps read") if apps.empty?

kinds = Hash.new(0)
text.each_line.drop(1).each { |l| kinds[l.split("\t", 2)[0].chomp] += 1 }
puts "#{ref} store read #{apps.size} apps from #{path} (lines: #{kinds.sort.map { |k, n| "#{k}=#{n}" }.join(' ')})"
apps.each do |a|
  shown = %w[requires min_os stage requires_min].filter_map do |k|
    v = a[k]
    next if v.nil? || v == "" || v == []
    "#{k}=#{v.inspect}"
  end
  puts "  #{a['id']} v#{a['version']} files=#{a['files'].size} #{shown.join(' ')}".rstrip
end
puts "#{ref} store: ok"
