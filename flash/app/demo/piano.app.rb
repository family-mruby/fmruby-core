# Piano - 1 octave keyboard with real-time APU control
# Hold keys to play notes, release to stop
# Control panel: channel select, sweep direction and speed

class PianoApp < FmrbApp
  # Note frequencies (C4..B4)
  NOTE_FREQS = [262, 277, 294, 311, 330, 349, 370, 392, 415, 440, 466, 494]

  # Noise period values per key (0-15, lower=higher pitch)
  # White keys: long-cycle noise, Black keys: short-cycle noise (bit7=0x80)
  NOISE_PERIODS = [
    0,        # C  - lowest rumble
    0x80 | 2, # C# - short metallic
    3,        # D
    0x80 | 4, # D# - short
    5,        # E
    6,        # F
    0x80 | 7, # F# - short
    8,        # G
    0x80 | 9, # G# - short
    10,       # A
    0x80 | 11,# A# - short
    13        # B  - highest hiss
  ]

  # White key indices (C=0, D=2, E=4, F=5, G=7, A=9, B=11)
  WHITE_KEYS = [0, 2, 4, 5, 7, 9, 11]
  # Black key indices (C#=1, D#=3, F#=6, G#=8, A#=10)
  BLACK_KEYS = [1, 3, 6, 8, 10]

  # Channel labels
  CH_LABELS = ["P1", "P2", "Tri", "Noi"]
  # Sweep direction labels
  SW_LABELS = ["OFF", "UP", "DN"]
  # Sweep speed labels
  SPD_LABELS = ["1", "2", "3"]
  # FmrbUI ids of the panel toggles (one per button, grouped per row)
  CH_IDS  = [:ch0, :ch1, :ch2, :ch3]
  SW_IDS  = [:sw0, :sw1, :sw2]
  SPD_IDS = [:spd0, :spd1, :spd2]
  # Sweep shift values for each speed (1=slow, 2=mid, 3=fast)
  SPD_SHIFTS = [7, 4, 1]

  # Panel height
  PANEL_H = 28

  # Colors (RGB332)
  COL_WHITE  = 0xFF
  COL_BLACK  = 0x00
  COL_GRAY   = 0x92
  COL_BG     = 0x49
  COL_TEXT   = 0xFF

  def initialize
    super()
    @audio = nil
    @active_key = -1
    @channel = 0      # 0=P1, 1=P2, 2=Tri, 3=Noi
    @sweep_dir = 0    # 0=OFF, 1=UP, 2=DOWN
    @sweep_spd = 0    # 0-2 index into SPD_SHIFTS
  end

  def on_create
    Log.info("Piano app started")
    @audio = FmrbAudio.new(self)
    build_panel
    draw_all
  end

  def on_update
    200
  end

  def on_event(ev)
    id = @ui.handle(ev)
    if id
      handle_panel(id)
      return
    end
    if ev[:type] == :mouse_down && ev[:y] >= PANEL_H
      key = hit_test(ev[:x], ev[:y])
      if key >= 0 && key != @active_key
        @active_key = key
        freq = (@channel == 3) ? NOISE_PERIODS[key] : NOTE_FREQS[key]
        @audio.note_on(@channel, freq, 10, 2, build_sweep)
        draw_all
      end
    elsif ev[:type] == :mouse_up && @active_key >= 0
      @audio.note_off(@channel)
      @active_key = -1
      draw_all
    elsif ev[:type] == :mouse_down || ev[:type] == :mouse_up
      @ui.flush                 # the pressed look of a panel button
    end
  end

  def on_destroy
    @audio.note_off(@channel) if @audio
    Log.info("Piano destroyed")
  end

  # Build sweep register value
  def build_sweep
    return 0 if @sweep_dir == 0
    negate = (@sweep_dir == 1) ? 0x08 : 0x00
    shift = SPD_SHIFTS[@sweep_spd]
    0x80 | (1 << 4) | negate | shift
  end

  # Is current channel a pulse channel?
  def pulse_ch?
    @channel == 0 || @channel == 1
  end

  # Control panel: three radio groups of FmrbUI toggles. Row 1 is the
  # channel, row 2 the sweep direction and speed.
  def build_panel
    @ui = FmrbUI.new(self, bg: COL_BG)
    btn_h = 12
    bx = 2
    i = 0
    while i < 4
      bw = (i < 2) ? 18 : 22
      @ui.toggle(CH_IDS[i], bx, 2, bw, btn_h, CH_LABELS[i], group: :ch,
                 on: i == @channel)
      bx += bw + 2
      i += 1
    end
    bx = 20
    i = 0
    while i < 3
      @ui.toggle(SW_IDS[i], bx, 16, 22, btn_h, SW_LABELS[i], group: :sw,
                 on: i == @sweep_dir)
      bx += 24
      i += 1
    end
    bx += 6
    i = 0
    while i < 3
      @ui.toggle(SPD_IDS[i], bx, 16, 12, btn_h, SPD_LABELS[i], group: :spd,
                 on: i == @sweep_spd)
      bx += 14
      i += 1
    end
    sync_panel
  end

  # A toggle the panel reports on release (FmrbUI). A sweep button that
  # does not apply (noise/triangle, or speed with the sweep off) changes
  # nothing, as before; sync_panel puts its look back.
  def handle_panel(id)
    i = CH_IDS.index(id)
    if i
      @channel = i
      @active_key = -1
    elsif pulse_ch?
      i = SW_IDS.index(id)
      if i
        @sweep_dir = i
      elsif @sweep_dir != 0
        i = SPD_IDS.index(id)
        @sweep_spd = i if i
      end
    end
    sync_panel
    draw_all
  end

  # A sweep group that does not apply shows no selection; the selection
  # itself is kept. (The toggles stay enabled: a disabled FmrbUI toggle
  # draws its label in the border colour, which is the button colour in the
  # default theme, so the label would vanish.)
  def sync_panel
    sw_on = pulse_ch?
    spd_on = sw_on && @sweep_dir != 0
    i = 0
    while i < 3
      @ui.set_on(SW_IDS[i], sw_on && i == @sweep_dir)
      @ui.set_on(SPD_IDS[i], spd_on && i == @sweep_spd)
      i += 1
    end
  end

  # Draw everything
  def draw_all
    @gfx.fill_rect(0, 0, @user_area_width, @user_area_height, COL_BG)
    @gfx.draw_text(2, 18, "Sw", COL_TEXT)
    draw_keyboard
    @ui.invalidate_all
    @ui.flush
  end

  # Draw piano keyboard
  def draw_keyboard
    x0 = 0
    y0 = PANEL_H
    w = @user_area_width
    h = @user_area_height - PANEL_H

    # White keys
    key_w = w / 7
    key_h = h - 2

    i = 0
    wn = WHITE_KEYS.length
    while i < wn
      note_idx = WHITE_KEYS[i]
      kx = x0 + i * key_w
      col = (@active_key == note_idx) ? COL_GRAY : COL_WHITE
      @gfx.fill_rect(kx + 1, y0 + 1, key_w - 2, key_h, col)
      i += 1
    end

    # Black keys
    bk_w = key_w * 2 / 3
    bk_h = key_h * 3 / 5
    bk_positions = [0, 1, 3, 4, 5]

    i = 0
    bn = BLACK_KEYS.length
    while i < bn
      note_idx = BLACK_KEYS[i]
      wi = bk_positions[i]
      kx = x0 + (wi + 1) * key_w - bk_w / 2
      col = (@active_key == note_idx) ? COL_GRAY : COL_BLACK
      @gfx.fill_rect(kx, y0 + 1, bk_w, bk_h, col)
      i += 1
    end
  end

  # Hit test for keyboard area
  def hit_test(mx, my)
    x0 = 0
    y0 = PANEL_H
    w = @user_area_width
    h = @user_area_height - PANEL_H
    key_w = w / 7
    key_h = h - 2
    bk_w = key_w * 2 / 3
    bk_h = key_h * 3 / 5

    return -1 if my < y0

    bk_positions = [0, 1, 3, 4, 5]
    i = 0
    bn = BLACK_KEYS.length
    while i < bn
      note_idx = BLACK_KEYS[i]
      wi = bk_positions[i]
      kx = x0 + (wi + 1) * key_w - bk_w / 2
      ky = y0 + 1
      if mx >= kx && mx < kx + bk_w && my >= ky && my < ky + bk_h
        return note_idx
      end
      i += 1
    end

    i = 0
    wn = WHITE_KEYS.length
    while i < wn
      note_idx = WHITE_KEYS[i]
      kx = x0 + i * key_w
      ky = y0 + 1
      if mx >= kx && mx < kx + key_w && my >= ky && my < ky + key_h
        return note_idx
      end
      i += 1
    end

    -1
  end
end
