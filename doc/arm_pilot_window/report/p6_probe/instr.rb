# instr.rb SRC_DIR DST_DIR NAME: a copy of arm_pilot that tells what it did, into /tmp/gaps.txt when a steer ends:
#   J view width held_back way ms...     when each jog went out
#   E ms                                 from the key's event to the first jog's return
#   P ms:shown:newest ...                each picture shown: the first joint's angle in it and the newest one heard
#   M used total                         the most seen of the VM's pool
require "fileutils"
src, dst, name = ARGV
FileUtils.rm_rf(dst); FileUtils.mkdir_p(dst)
Dir["#{src}/*.{rb,toml,png}"].each { |f| FileUtils.cp(f, dst + "/" + File.basename(f).sub(/^arm_pilot\./, "#{name}.")) }
m = "#{dst}/#{name}.app.rb"
s = File.read(m)
way = File.read("#{src}/picture.rb").include?("WAYS") ? "@picture.way" : "'c'"
s.sub!(/^    @jogs << .*\n/) { |l| l + "    probe(moving)\n" } or abort "jog"
s.sub!("return if @jogs.size >= JOGS_ON_THE_WAY\n", "return probe_held if @jogs.size >= JOGS_ON_THE_WAY\n") or
  s.sub!("return if moving && @jogs.size > 0 &&", "return probe_held if moving && @jogs.size > 0 &&") or abort "held"
s.sub!("    @stick.take(ev)\n", "    @p_ev = Machine.uptime_us if ev[:type] == :key_down && !@stick.p_held? && !@jogging\n    @stick.take(ev)\n") or abort "ev"
s.sub!(/^      @gfx.present if (whole|draw_picture.*)\n/) { |l| l.sub("@gfx.present if #{$1}", "if #{$1}\n        @gfx.present\n        probe_picture\n      end") } or abort "present"
s.sub!(/^    @glide.take\(.*\n/) { |l| l + "    (@p_h ||= []) << \"\#{@glided_at}:\#{format('%.2f', st['angles'][0])}\" if @jogging\n" } or abort "hear"
s.sub!("  def collect_hand\n", <<R + "  def collect_hand\n")
  def probe_held
    @g_skip = (@g_skip || 0) + 1
    nil
  end

  def probe_picture
    return unless @jogging
    (@p_p ||= []) << "\#{Machine.board_millis}:\#{format('%.2f', @glide.now[0])}:\#{format('%.2f', @glide.p_to[0])}"
  end

  def probe(moving)
    now = Machine.board_millis
    (@g_t ||= []) << now
    if @p_ev
      @p_e = Machine.uptime_us - @p_ev
      @p_ev = nil
    end
    if @g_t.size % 5 == 1
      n = FmrbApp.pool_used
      @p_m = n if @p_m.nil? || n > @p_m
    end
    return if moving
    me = FmrbApp.ps.find { |a| a[:name].start_with?("Arm") }
    File.open("/tmp/gaps.txt", "a") do |o|
      o.puts "J \#{@view} \#{@user_area_width} \#{@g_skip || 0} \#{#{way}} \#{@g_t.join(' ')}"
      o.puts "E \#{@view} \#{@user_area_width} \#{(@p_e || 0) / 1000.0}"
      o.puts "P \#{@view} \#{@user_area_width} \#{#{way}} \#{(@p_p || []).join(' ')}"
      o.puts "H \#{(@p_h || []).join(' ')}"
      o.puts "M \#{@p_m} \#{me ? me[:mem_total] : 0}"
    end
    @g_t = []
    @p_p = []
    @p_h = []
    @g_skip = 0
  end

R
File.write(m, s)
File.write("#{dst}/stick.rb", File.read("#{dst}/stick.rb").sub("  # Nothing is held.\n", "  def p_held? = @forward || @back || @left || @right || @up || @down\n\n  # Nothing is held.\n"))
File.write("#{dst}/picture.rb", File.read("#{dst}/picture.rb").sub("  attr_reader :now\n", "  attr_reader :now\n  def p_to = @to\n"))
t = File.read("#{dst}/#{name}.app.toml")
File.write("#{dst}/#{name}.app.toml", t.sub('app_screen_name = "Arm Pilot"', "app_screen_name = \"Arm #{name}\"").sub(/app_id = .*/, "app_id = \"#{name}\""))
