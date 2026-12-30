# Trail Duel - two players leave a trail and must not run into one
# (doc/cloudflare/instruction_g1.md).
#
#   Gamepad 0 is 1P, gamepad 1 is 2P: the D-pad turns, any button joins.
#   Keyboard: 1P arrows, joins with Enter; 2P W A S D, joins with Space.
#   Esc ends the game.
#
# Whoever has not joined when the round starts is played by the computer. The
# rules are in trail_rules.rb. During a round only the cells that changed are
# drawn, and between rounds the trails are taken back from their beginning.

require "/app/game/trail_duel/trail_rules"

class TrailDuelApp < FmrbApp
  # The size of the board and the speed: CELL * COLS x CELL * ROWS has to fit
  # below the header on 426 x 240.
  CELL = 6
  COLS = 70
  ROWS = 36
  STEP_MS = 100
  WINS = 3                # rounds for the match

  JOIN_MS   = 5000        # waiting for another player after the first
  READY_MS  = 1200
  RESULT_MS = 1500
  ERASE_MS  = 30          # between two pieces of the trails going away
  ERASE_CELLS = 6         # of each trail at once

  HEADER_H = 18
  C_BACK   = 0x00
  C_BORDER = 0x6D
  C_TEXT   = 0xFF
  C_DIM    = 0x92
  C_TRAIL  = [0x13, 0xC8]    # blue, orange
  C_HEAD   = [0x1F, 0xFC]    # cyan, yellow
  C_CRASH  = 0xE3
  LAMP_X   = [14, 28, 14, 0] # up, right, down, left
  LAMP_Y   = [0, 10, 20, 10]

  # A turn of each player: channel, pitch, how loud (0 to 15).
  TURN_PITCH = [740, 554]
  TURN_LOUD  = 3
  LOUD       = 5

  def on_create
    @audio = FmrbAudio.new(self)
    @quiet_at = [nil, nil, nil, nil]     # for each channel, when its note ends
    @x0 = (@user_area_width - COLS * CELL) / 2
    @y0 = HEADER_H + (@user_area_height - HEADER_H - ROWS * CELL) / 2
    @rules = TrailRules.new(COLS, ROWS, Machine.board_millis)
    @held = [[false, false, false, false], [false, false, false, false]]
    clear_user_area(C_BACK)
    @gfx.draw_rect(@x0 - 1, @y0 - 1, COLS * CELL + 2, ROWS * CELL + 2, C_BORDER)
    show_title
    @gfx.present
  end

  # ---- time ----------------------------------------------------------------

  def on_update
    now = Machine.board_millis
    end_notes(now)
    case @state
    when :title  then update_title(now)
    when :ready  then start_running(now) if now >= @until
    when :run    then return update_run(now)
    when :result then start_erasing if now >= @until
    when :erase  then return update_erase
    end
    50
  end

  def update_title(now)
    return unless @until
    if now >= @until
      start_match(now)
    else
      seconds = (@until - now) / 1000 + 1
      if seconds != @seconds
        @seconds = seconds
        show_message("START IN #{seconds}")
        @gfx.present
      end
    end
  end

  def update_run(now)
    late = now - @next_step
    return -late if late < 0
    @next_step = late > STEP_MS ? now + STEP_MS : @next_step + STEP_MS
    @rules.cpu_turn(0) unless @joined[0]
    @rules.cpu_turn(1) unless @joined[1]
    old0 = last_cell(0)
    old1 = last_cell(1)
    winner = @rules.step
    if winner
      finish_round(winner, now)
      return 50
    end
    draw_cell(old0, C_TRAIL[0])
    draw_cell(old1, C_TRAIL[1])
    draw_head(0)
    draw_head(1)
    @gfx.present
    wait = @next_step - Machine.board_millis
    wait > 1 ? wait : 1
  end

  def update_erase
    done = true
    player = 0
    while player < 2
      trail = @rules.trail(player)
      n = 0
      while n < ERASE_CELLS && @erased + n < trail.length
        draw_cell(trail[@erased + n], C_BACK)
        n += 1
      end
      done = false if @erased + n < trail.length
      player += 1
    end
    @erased += ERASE_CELLS
    if done
      if @wins[0] >= WINS || @wins[1] >= WINS
        @rules.start_round
        show_title
      else
        start_round(Machine.board_millis)
      end
    end
    @gfx.present
    ERASE_MS
  end

  # ---- the course of a match -----------------------------------------------

  def show_title
    @state = :title
    @joined = [false, false]
    @wins = [0, 0]
    @until = nil
    @seconds = nil
    draw_header
    show_message("FIRST TO #{WINS} ROUNDS")
    @gfx.set_text_size(2)
    draw_centered(@y0 + 26, "TRAIL DUEL", C_TEXT)
    @gfx.set_text_size(1)
    draw_centered(@y0 + 52, "TURN WITH THE D-PAD, HIT NOTHING", C_DIM)
    draw_join(0)
    draw_join(1)
    draw_centered(@y0 + 190, "KEYS  1P: ARROWS, ENTER JOINS   2P: W A S D, SPACE JOINS", C_DIM)
    draw_centered(@y0 + 202, "ESC: QUIT", C_DIM)
  end

  # The first to join waits a while for the other; joining again starts.
  def join(player)
    now = Machine.board_millis
    if @joined[player]
      @until = now
    else
      @until = now + (@joined[1 - player] ? 700 : JOIN_MS)
      @joined[player] = true
      draw_join(player)
      @gfx.present
    end
  end

  def start_match(now)
    @gfx.fill_rect(@x0, @y0, COLS * CELL, ROWS * CELL, C_BACK)
    @wins = [0, 0]
    start_round(now)
    @gfx.present
  end

  def start_round(now)
    @rules.start_round
    draw_header
    draw_head(0)
    draw_head(1)
    show_message("READY")
    beep(FmrbAudio::CH_PULSE1, 440, LOUD, 120)
    @state = :ready
    @until = now + READY_MS
  end

  def start_running(now)
    show_message("GO")
    beep(FmrbAudio::CH_PULSE1, 880, LOUD, 250)
    @state = :run
    @next_step = now
  end

  def finish_round(winner, now)
    # Down, and a thud.
    beep(FmrbAudio::CH_PULSE1, 330, LOUD, 400, 0xA2)
    beep(FmrbAudio::CH_NOISE, 8, LOUD, 150)
    draw_cell(last_cell(0), C_CRASH) if @rules.crashed?(0)
    draw_cell(last_cell(1), C_CRASH) if @rules.crashed?(1)
    if winner < 0
      show_message("DRAW")
    else
      @wins[winner] += 1
      draw_header
      show_message(@wins[winner] >= WINS ? "#{name_of(winner)} WINS THE MATCH" : "#{name_of(winner)} WINS THE ROUND")
    end
    @gfx.present
    @state = :result
    @until = now + (@wins[0] >= WINS || @wins[1] >= WINS ? RESULT_MS * 2 : RESULT_MS)
  end

  def start_erasing
    @state = :erase
    @erased = 0
  end

  # ---- input ---------------------------------------------------------------

  def on_event(ev)
    case ev[:type]
    when :gamepad_down then pad(ev[:gamepad_id], ev[:button], true)
    when :gamepad_up   then pad(ev[:gamepad_id], ev[:button], false)
    when :key_down     then key(ev[:scancode], true)
    when :key_up       then key(ev[:scancode], false)
    end
  end

  def pad(player, button, down)
    return if player != 0 && player != 1
    case button
    when FmrbConst::GP_UP    then direction(player, TrailRules::UP, down)
    when FmrbConst::GP_RIGHT then direction(player, TrailRules::RIGHT, down)
    when FmrbConst::GP_DOWN  then direction(player, TrailRules::DOWN, down)
    when FmrbConst::GP_LEFT  then direction(player, TrailRules::LEFT, down)
    else join(player) if down && @state == :title
    end
  end

  def key(code, down)
    case code
    when FmrbConst::KEY_UP    then direction(0, TrailRules::UP, down)
    when FmrbConst::KEY_RIGHT then direction(0, TrailRules::RIGHT, down)
    when FmrbConst::KEY_DOWN  then direction(0, TrailRules::DOWN, down)
    when FmrbConst::KEY_LEFT  then direction(0, TrailRules::LEFT, down)
    when FmrbConst::KEY_W     then direction(1, TrailRules::UP, down)
    when FmrbConst::KEY_D     then direction(1, TrailRules::RIGHT, down)
    when FmrbConst::KEY_S     then direction(1, TrailRules::DOWN, down)
    when FmrbConst::KEY_A     then direction(1, TrailRules::LEFT, down)
    when FmrbConst::KEY_ENTER, FmrbConst::KEY_KP_ENTER
      join(0) if down && @state == :title
    when FmrbConst::KEY_SPACE then join(1) if down && @state == :title
    when FmrbConst::KEY_ESC   then stop if down
    end
  end

  # On the title a lamp shows what is held; in a round the head points the new
  # way at once, before the step that takes it there.
  def direction(player, dir, down)
    return if @held[player][dir] == down
    @held[player][dir] = down
    if @state == :title
      draw_lamp(player, dir)
      @gfx.present
    elsif down && @joined[player] && (@state == :run || @state == :ready)
      if @rules.turn(player, dir)
        draw_head(player)
        @gfx.present
        beep(player, TURN_PITCH[player], TURN_LOUD, 40)
      end
    end
  end

  # ---- sound ---------------------------------------------------------------

  # A short note; the updates end it, which come at least every 100 ms.
  def beep(channel, pitch, loud, ms, sweep = 0)
    @audio.note_on(channel, pitch, loud, 1, sweep)
    @quiet_at[channel] = Machine.board_millis + ms
  end

  def end_notes(now)
    channel = 0
    while channel < 4
      at = @quiet_at[channel]
      if at && now >= at
        @audio.note_off(channel)
        @quiet_at[channel] = nil
      end
      channel += 1
    end
  end

  def on_destroy
    end_notes(Machine.board_millis + 10_000)
  end

  # ---- drawing -------------------------------------------------------------

  def last_cell(player)
    @rules.y(player) * COLS + @rules.x(player)
  end

  def draw_cell(cell, color)
    @gfx.fill_rect(@x0 + cell % COLS * CELL, @y0 + cell / COLS * CELL, CELL, CELL, color)
  end

  # A cell with a dark notch on the side it is heading for.
  def draw_head(player)
    x = @x0 + @rules.x(player) * CELL
    y = @y0 + @rules.y(player) * CELL
    dir = @rules.heading(player)
    @gfx.fill_rect(x, y, CELL, CELL, C_HEAD[player])
    @gfx.fill_rect(x + 2 + TrailRules::DX[dir] * 2, y + 2 + TrailRules::DY[dir] * 2, 2, 2, C_BACK)
  end

  def name_of(player)
    name = player == 0 ? "1P" : "2P"
    @joined[player] ? name : "#{name} (CPU)"
  end

  # The names and the rounds won, at the two sides.
  def draw_header
    @gfx.fill_rect(0, 0, @user_area_width, HEADER_H - 1, C_BACK)
    i = 0
    while i < WINS
      draw_pip(@x0 + 54 + i * 10, @wins[0] > i, 0)
      draw_pip(@user_area_width - @x0 - 60 - i * 10, @wins[1] > i, 1)
      i += 1
    end
    @gfx.draw_text(@x0, 5, @state == :title ? "1P" : name_of(0), C_HEAD[0])
    name = @state == :title ? "2P" : name_of(1)
    @gfx.draw_text(@user_area_width - @x0 - @gfx.text_width(name), 5, name, C_HEAD[1])
  end

  def draw_pip(x, won, player)
    if won
      @gfx.fill_rect(x, 5, 7, 7, C_HEAD[player])
    else
      @gfx.fill_rect(x, 5, 7, 7, C_BACK)
      @gfx.draw_rect(x, 5, 7, 7, C_BORDER)
    end
  end

  # In the middle of the header.
  def show_message(text)
    @gfx.fill_rect(@user_area_width / 2 - 100, 0, 200, HEADER_H - 1, C_BACK)
    draw_centered(5, text, C_TEXT)
  end

  def draw_centered(y, text, color)
    @gfx.draw_text((@user_area_width - @gfx.text_width(text)) / 2, y, text, color)
  end

  # A player's half of the title: the name, whether it joined, the lamps.
  def draw_join(player)
    x = @user_area_width / 4 + player * @user_area_width / 2
    text = @joined[player] ? "JOINED" : "PRESS A BUTTON"
    @gfx.fill_rect(x - 60, @y0 + 80, 120, 34, C_BACK)
    @gfx.set_text_size(2)
    @gfx.draw_text(x - 12, @y0 + 80, player == 0 ? "1P" : "2P", C_HEAD[player])
    @gfx.set_text_size(1)
    @gfx.draw_text(x - @gfx.text_width(text) / 2, @y0 + 102, text, @joined[player] ? C_TEXT : C_DIM)
    dir = 0
    while dir < 4
      draw_lamp(player, dir)
      dir += 1
    end
  end

  def draw_lamp(player, dir)
    x = @user_area_width / 4 + player * @user_area_width / 2 - 18 + LAMP_X[dir]
    y = @y0 + 126 + LAMP_Y[dir]
    @gfx.fill_rect(x, y, 9, 9, @held[player][dir] ? C_HEAD[player] : C_BACK)
    @gfx.draw_rect(x, y, 9, 9, C_BORDER)
  end
end
