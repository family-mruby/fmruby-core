# ruby -r this motion.rb: writes when each jog came
require "#{File.expand_path("../../../../../..", __dir__)}/asterism/examples/arm/lib/motion"
OUT = File.open(ENV.fetch("JOGS"), "a"); OUT.sync = true
module Count
  def jog(v, from:, **o) = (OUT.puts("#{Process.clock_gettime(Process::CLOCK_REALTIME)} #{v.map(&:to_f).join(',')}"); super)
end
Arm::Motion.prepend(Count)
