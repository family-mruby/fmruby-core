# measure.rb - boot time and CPU time of the firmware under Node.js, the edge
# build beside the threaded one (doc/cloudflare/report/e1.md).
#
#   ruby edge/tools/measure.rb [--runs=N] <name>=<core.js>[,edge] ...
#
# Each run gets a fresh copy of the staged storage (rake edge:flash). The boot
# is timed from the start of node to the log line the kernel writes when the
# desktop is up, with the CPU time of the whole process at that moment. Then
# drive.js measures 10 s at rest, 10 s of typing in the shell and 10 s of a
# game, all with the same commands.

require "fileutils"
require "open3"
require "tmpdir"

ROOT = File.expand_path("../..", __dir__)
STAGED = File.join(ROOT, "edge/build/root/flash")
DRIVE = File.join(ROOT, "wasm/tools/drive.js")
UP = /Boot complete/
TYPE = ["text:abcdefghijklmnopqrstuvwxyz"] * 6
CMDS = ["wait:6000", "mem:", "cpu:10000",
        "launch:default/shell", "wait:3000", "typing:", *TYPE, "typed:", "mem:",
        "launch:/app/game/flappy.app.rb", "wait:3000", "cpu:10000", "mem:"]
HZ = 100.0

def cpu_ms(pid)
  f = File.read("/proc/#{pid}/stat").sub(/.*\) /, "").split
  (f[11].to_i + f[12].to_i) * 1000 / HZ
end

runs = 3
builds = []
ARGV.each do |a|
  if a =~ /\A--runs=(\d+)\z/ then runs = $1.to_i
  else
    name, rest = a.split("=", 2)
    file, kind = rest.split(",")
    builds << [name, File.expand_path(file), kind == "edge"]
  end
end
abort "usage: see the head of #{__FILE__}" if builds.empty?
abort "#{STAGED} is missing: rake edge:flash" unless Dir.exist?(STAGED)

runs.times do |i|
  builds.each do |name, file, edge|
    Dir.mktmpdir do |dir|
      FileUtils.cp_r(STAGED, File.join(dir, "flash"))
      args = ["node", DRIVE, *(edge ? ["--edge"] : []), "--core=#{file}", *CMDS]
      t0 = Process.clock_gettime(Process::CLOCK_MONOTONIC)
      up = nil
      Open3.popen2e(*args, chdir: dir) do |_in, out, th|
        out.each_line do |line|
          line = line.scrub
          if up.nil? && line =~ UP
            up = [(Process.clock_gettime(Process::CLOCK_MONOTONIC) - t0) * 1000, cpu_ms(th.pid)]
            puts format("%s run %d: desktop up after %.0f ms, cpu %.0f ms", name, i + 1, *up)
          elsif line.start_with?("drive:")
            puts "#{name} run #{i + 1}: #{line.sub('drive: ', '')}"
          end
        end
      end
      puts "#{name} run #{i + 1}: the desktop never came up" unless up
    end
  end
end
