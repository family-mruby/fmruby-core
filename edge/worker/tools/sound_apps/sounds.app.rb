#---fmrb
# app_screen_name = "sounds"
#---
# sounds.app.rb - for sound.mjs: what is asked for with a key.
#   1: a tone, the first pulse channel at 440 Hz   2: a song   3: neither
#   n: a line in /home/song.txt with the time of the machine in ms, and how far
#      the song is in frames of 1/60 s
class SoundsApp < FmrbApp
  SONG = "/usr/share/sounds/nsf/after_the_rain.nsf"

  def on_create
    @audio = FmrbAudio.new(self)
    say("ready")
  end

  def on_event(ev)
    return unless ev[:type] == :key_down
    case ev[:scancode]
    when 30 then say("tone"); @audio.note_on(FmrbAudio::CH_PULSE1, 440, 8, 2, 0)
    when 31 then say("song"); @audio.play(SONG)
    when 32 then say("quiet"); silence
    when 17 then note
    end
  end

  def on_destroy
    silence
  end

  def silence
    @audio.note_off(FmrbAudio::CH_PULSE1)
    @audio.stop
  end

  def note
    song = @audio.nsf_status
    now = Machine.board_millis
    File.open("/home/song.txt", "a") { |f| f.write("#{now} #{song ? song[:frames] : -1}\n") }
    say("noted")
  end

  def say(text)
    clear_user_area
    @gfx.draw_text(4, 4, text, theme_fg)
    @gfx.present
  end
end
