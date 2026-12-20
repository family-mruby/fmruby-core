# Does midilib (a gem of plain Ruby, put on the SD card) run in the VM?
# (doc/rack_server N7). It requires midilib, reads .mid files and logs the
# same summary line tools-side CRuby makes (format, ppqn, tracks, events,
# notes and a sum over the notes' times and pitches), builds a short song
# and writes it to /home/n7_written.mid, then plays the notes it read from
# scale.mid on the built-in sound chip through FmrbMidi. Each step logs one
# line beginning `midilib_probe:`. It keeps running when done, so that
# `ps` shows the VM's peak; kill it then.
class GemMidilibProbeApp < FmrbApp
  FILES = ["/usr/share/sounds/midi/joplin_entertainer.mid", "/usr/share/sounds/midi/scale.mid",
           "/usr/share/sounds/midi/bach_polonaise_bwv117a.mid", "/mnt/sd/n7/test.mid"]
  PLAY = "/usr/share/sounds/midi/scale.mid"
  OUT = "/home/n7_written.mid"

  def on_create
    @step = 0
    @notes = nil
  end

  def say(msg)
    Log.info("midilib_probe: #{msg}")
  end

  def summary(path)
    seq = MIDI::Sequence.new
    File.open(path, "rb") { |f| seq.read(f) }
    notes = 0
    ev = 0
    sum = 0
    seq.each do |t|
      t.each do |e|
        ev += 1
        if e.is_a?(MIDI::NoteOn) && e.velocity > 0
          notes += 1
          sum = (sum * 31 + e.time_from_start * 7 + e.note * 3 + e.channel) % 1000000007
        end
      end
    end
    line = "#{File.basename(path)} fmt=#{seq.format} ppqn=#{seq.ppqn} tracks=#{seq.tracks.size} " \
           "events=#{ev} notes=#{notes} sum=#{sum} bpm=#{seq.bpm.round(2)}"
    [seq, line]
  end

  def build
    seq = MIDI::Sequence.new
    t = MIDI::Track.new(seq)
    seq.tracks << t
    t.events << MIDI::Tempo.new(MIDI::Tempo.bpm_to_mpq(120))
    t.events << MIDI::MetaEvent.new(MIDI::META_SEQ_NAME, "n7 probe")
    t2 = MIDI::Track.new(seq)
    seq.tracks << t2
    t2.name = "melody"
    t2.events << MIDI::ProgramChange.new(0, 0, 0)
    q = seq.note_to_delta("quarter")
    [60, 62, 64, 65, 67, 69, 71, 72].each do |n|
      t2.events << MIDI::NoteOn.new(0, n, 100, 0)
      t2.events << MIDI::NoteOff.new(0, n, 100, q)
    end
    t2.recalc_times
    seq
  end

  def guard
    yield
  rescue Exception => e
    say("error #{e.class}: #{e.message} #{(e.backtrace || []).first(6).join(' | ')}")
    @step = 99
  end

  def on_update
    case @step
    when 0
      # CRubyCompat (and the gems that come with it) first, on its own: the
      # require of any gem on the card prepares it
      GC.start
      c0 = FmrbApp.pool_used
      ct = Machine.board_millis
      CRubyCompat
      GC.start
      say("compat ms=#{Machine.board_millis - ct} kept=#{(FmrbApp.pool_used - c0) / 1024}KB")
      before = FmrbApp.pool_used
      t0 = Machine.board_millis
      guard { require "midilib" }
      return 1000 if @step == 99
      t1 = Machine.board_millis
      after = FmrbApp.pool_used
      GC.start
      say("require ok #{MIDI::Version} ms=#{t1 - t0} used_before=#{before / 1024}KB " \
          "used_after=#{after / 1024}KB kept_after_gc=#{FmrbApp.pool_used / 1024}KB features=#{$LOADED_FEATURES.size}")
      @step = 1
    when 1
      guard do
        FILES.each do |p|
          t0 = Machine.board_millis
          seq, line = summary(p)
          say("#{line} ms=#{Machine.board_millis - t0} used=#{FmrbApp.pool_used / 1024}KB")
          @play_seq = seq if p == PLAY
          seq = nil
          GC.start
        end
      end
      @step = 2 unless @step == 99
    when 2
      guard do
        t0 = Machine.board_millis
        File.open(OUT, "wb") { |f| build.write(f) }
        t1 = Machine.board_millis
        _, line = summary(OUT)
        say("written #{OUT} size=#{File.size(OUT)} ms=#{t1 - t0}")
        say(line)
        @step = 3
      end
    when 3
      # The notes of PLAY as [at_ms, :on/:off, note, velocity, channel]
      seq = @play_seq
      ms_per_tick = 60000.0 / (seq.bpm * seq.ppqn)
      @notes = []
      seq.each do |t|
        t.each do |e|
          at = (e.time_from_start * ms_per_tick).to_i
          if e.is_a?(MIDI::NoteOn) && e.velocity > 0
            @notes << [at, true, e.note, e.velocity, e.channel]
          elsif e.is_a?(MIDI::NoteOff) || e.is_a?(MIDI::NoteOn)
            @notes << [at, false, e.note, 0, e.channel]
          end
        end
      end
      @notes.sort! { |a, b| a[0] <=> b[0] }
      # the built-in chip, and the serial MIDI port where there is one
      # (the simulation's FIFO, tools/fmrb_midi_monitor.rb)
      @devs = [FmrbMidi.device(self)]
      ser = FmrbMidi.serial_device
      @devs << ser if ser
      @t0 = Machine.board_millis
      @sent = 0
      say("play #{PLAY} to #{@devs.size} devices, #{@notes.size} events, last at #{@notes.last[0]} ms")
      @step = 40
      @wait_until = Machine.board_millis + 3000
    when 40
      # time to start the audio probe on the host
      @step = 4 if Machine.board_millis >= @wait_until
      @t0 = Machine.board_millis
    when 4
      now = Machine.board_millis - @t0
      while !@notes.empty? && @notes[0][0] <= now
        _, on, n, v, ch = @notes.shift
        @devs.each do |d|
          if on
            d.note_on(n, v, channel: ch)
          else
            d.note_off(n, 0, channel: ch)
          end
        end
        @sent += 1
      end
      FmrbMidi.tick
      if @notes.empty?
        say("played #{@sent} events in #{now} ms")
        @step = 5
      end
      return 5
    end
    100
  end
end
