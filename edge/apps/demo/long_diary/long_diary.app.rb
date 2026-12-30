# Long Diary - an entry every so often, also when nobody has the machine open
# (doc/cloudflare/instruction_s1.md). It can move to another machine and back
# in the middle of it (instruction_s2.md); each entry says where it was written.
#
#   Left, right: how long between two entries (from the next one on)
#   Enter: begin
#
# A Task writes an entry and sleeps. What it has written it keeps in @entries
# and never reads back from /home/diary.txt: that the list goes on shows that
# the program does.

class LongDiaryApp < FmrbApp
  FILE = "/home/diary.txt"
  EVERY = [[15, "15 seconds"], [60, "1 minute"], [600, "10 minutes"], [3600, "1 hour"], [86400, "1 day"]]
  LINE_H = 11

  def on_create
    @every = 2
    @entries = []
    @home = here
    # The entries are in the time of the machine at home, wherever they are
    # written.
    now = Time.now
    @zone = Time.gm(now.year, now.month, now.day, now.hour, now.min, now.sec).to_i - now.to_i
    draw
  end

  # A copy: the constant itself, moved, is the one of the machine it comes to.
  def here
    FmrbConst::BOARD.dup
  end

  # On another machine, or back: what was drawn did not come along.
  def on_restore
    if here == @home
      written = 0
      written += 1 while written < @entries.size && @entries[-1 - written][1] != @home
      @away = "#{written} written while away"
    else
      @away = nil
    end
    draw
  end

  # In the Task's block self is not the app.
  def begin_diary
    app = self
    @next_at = Time.now
    @task = Task.new(name: "diary") { app.write_diary }
  end

  def write_diary
    count = 0
    loop do
      count += 1
      now = Time.now
      @entries << ["#{count}  #{clock(now)}", here]
      File.open(FILE, "a") { |f| f.write("#{count}: #{clock(now)}, #{@entries.size} in the list\n") }
      seconds = EVERY[@every][0]
      @next_at = now + seconds
      @changed = true
      sleep seconds
    end
  end

  def on_event(ev)
    return unless ev[:type] == :key_down
    case ev[:scancode]
    when FmrbConst::KEY_LEFT  then @every -= 1 if @every > 0
    when FmrbConst::KEY_RIGHT then @every += 1 if @every < EVERY.size - 1
    when FmrbConst::KEY_ENTER, FmrbConst::KEY_KP_ENTER then begin_diary unless @task
    else return
    end
    @changed = true
  end

  def on_update
    draw if @changed
    100
  end

  def draw
    @changed = false
    clear_user_area
    @gfx.draw_text(4, 4, "Every < #{EVERY[@every][1]} >", theme_accent)
    if @task
      @gfx.draw_text(4, 4 + LINE_H, "Next: #{clock(@next_at)}", theme_fg)
    else
      @gfx.draw_text(4, 4 + LINE_H, "Enter: begin", theme_fg)
    end
    top = 6 + LINE_H * 2
    @gfx.draw_line(4, top, @user_area_width - 5, top, theme_border)
    top += 4
    if @away
      @gfx.draw_text(4, top, @away, theme_accent)
      top += LINE_H
    end
    rows = (@user_area_height - top) / LINE_H
    i = @entries.size > rows ? @entries.size - rows : 0
    while i < @entries.size
      text, where = @entries[i]
      @gfx.draw_text(4, top, "#{text}  #{where}", theme_fg)
      top += LINE_H
      i += 1
    end
    @gfx.present
  end

  def clock(time)
    time = Time.at(time.to_i + @zone).gmtime
    format("%04d-%02d-%02d %02d:%02d:%02d", time.year, time.month, time.day, time.hour, time.min, time.sec)
  end
end
