# pack.rb - the storage of a first boot as one file, for the edge host
# (format: edge/backend/files_edge.c).
#
#   ruby edge/tools/pack.rb <directory> <output>
#
# The directory is taken with its own name ("flash/etc/..."). What goes into it
# is decided by who stages it (rake edge:flash: tracked files only).

dir, output = ARGV
abort "usage: pack.rb <directory> <output>" unless output && Dir.exist?(dir)

parent = File.dirname(File.expand_path(dir))
root = File.basename(File.expand_path(dir))
paths = [root] + Dir.glob("#{root}/**/*", File::FNM_DOTMATCH, base: parent)
                    .reject { |p| File.basename(p) == "." }.sort
out = "FMRBPAK1".b
paths.each do |path|
  full = File.join(parent, path)
  is_dir = File.directory?(full)
  data = is_dir ? "".b : File.binread(full)
  out << (is_dir ? "d" : "f") << [path.bytesize, data.bytesize].pack("VV") << path.b << data
end
File.binwrite(output, out)
puts "pack.rb: #{paths.size} entries, #{out.bytesize} bytes"
