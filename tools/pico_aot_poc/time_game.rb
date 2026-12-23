# Makes a copy of a game that logs how long each part of a frame takes:
#   ruby tools/pico_aot_poc/time_game.rb <game.app.rb> <out.app.rb> method...
# Each named method (no arguments, called once a frame or so) is wrapped; one
# line per 60 calls of the first: average and longest microseconds.
src, out, *names = ARGV
s = File.read(src)
names.each { |n| s.sub!(/^  def #{n}(\(.*\))?$/) { "  def #{n}__t#{$1}" } or abort "no #{n}" }
wrap = names.map do |n|
  sig = File.read(src)[/^  def #{n}(\(.*\))?$/, 1].to_s
  <<~R.gsub(/^/, "  ")
    def #{n}#{sig}
      t = FmrbApp.uptime_us
      r = #{n}__t#{sig}
      paot_note(:#{n}, FmrbApp.uptime_us - t)
      r
    end
  R
end.join("\n")
note = <<~R.gsub(/^/, "  ")
  def paot_note(k, d)
    @paot ||= {}
    a = (@paot[k] ||= [0, 0, 0])
    a[0] += 1
    a[1] += d
    a[2] = d if d > a[2]
    return unless k == :#{names[0]} && a[0] >= 60
    Log.info("PGAME " + @paot.map { |n, v| "\#{n}=\#{v[1] / 60}/\#{v[2]}" }.join(" "))
    @paot = {}
  end
R
i = s.rindex(/^end\s*$/) or abort "no class end"
# the app class may be followed by a line that starts it
File.write(out, s[0...i] + "\n" + note + "\n" + wrap + s[i..])
