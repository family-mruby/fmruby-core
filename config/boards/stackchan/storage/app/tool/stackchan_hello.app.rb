# First screen of the M5Stack StackChan (config/boards/stackchan/, its
# startup_app until the face app comes, doc/stackchan/plan.md): shows at a
# glance that the panel is upright, that its colours are right and that every
# edge is on the glass, and how to reach the board.
#
#   - a one-pixel white frame on the very edge of the screen
#   - the title at the top, in the Japanese font, and a block going round in
#     the title band: a frozen board shows as a still picture
#   - red, green, blue and white bands, each with its own name
#   - WiFi: the address and the mDNS name, or what it is waiting for
#
# Only what changed is drawn after the first picture. No input.

class StackChanHelloApp < FmrbApp
  TICK_MS = 250
  WIFI_POLL_MS = 1000

  COL_BG = 0x00
  COL_FG = 0xFF
  COL_DIM = 0x92
  COL_TITLE = 0x25
  COL_OK = 0x1C
  COL_WAIT = 0xF4

  # Name, its colour, the colour of the text on it (RGB332)
  BANDS = [
    ["赤 RED", 0xE0, 0xFF],
    ["緑 GREEN", 0x1C, 0x00],
    ["青 BLUE", 0x03, 0xFF],
    ["白 WHITE", 0xFF, 0x00]
  ]

  TITLE_H = 28
  FOOT_H = 64

  def on_create
    @phase = 0
    @wifi_at = nil
    @wifi_key = nil
    layout(@user_area_width, @user_area_height)
    Log.info("stackchan_hello: #{FmrbConst::BOARD} #{@w}x#{@h} v#{FmrbConst::OS_VERSION}")
    redraw
  end

  def on_resize(new_width, new_height)
    layout(new_width, new_height)
    redraw
  end

  def on_update
    now = Machine.board_millis
    if @wifi_at.nil? || now - @wifi_at >= WIFI_POLL_MS
      @wifi_at = now
      draw_wifi if poll_wifi
    end
    @phase = (@phase + 1) % 4
    draw_spinner
    @gfx.present
    TICK_MS
  end

  private

  def layout(w, h)
    @w = w
    @h = h
  end

  def redraw
    @gfx.fill_rect(0, 0, @w, @h, COL_BG)
    @gfx.fill_rect(0, 0, @w, TITLE_H, COL_TITLE)
    @gfx.set_font(:ja, 16)
    @gfx.draw_text(8, 6, "スタックチャン", COL_FG)
    @gfx.set_font(:default)
    @gfx.draw_text(130, 10, "Family mruby #{FmrbConst::OS_VERSION}", COL_FG)
    draw_bands
    @wifi_at = Machine.board_millis
    poll_wifi
    draw_wifi
    @gfx.draw_rect(0, 0, @w, @h, COL_FG)
    draw_spinner
    @gfx.present
  end

  # Side by side, from left to right in the order of BANDS.
  def draw_bands
    top = TITLE_H
    h = @h - TITLE_H - FOOT_H
    n = BANDS.size
    i = 0
    @gfx.set_font(:ja, 16)
    while i < n
      name, col, ink = BANDS[i]
      x = @w * i / n
      @gfx.fill_rect(x, top, @w * (i + 1) / n - x, h, col)
      @gfx.draw_text(x + 6, top + 8, name, ink)
      i += 1
    end
  end

  # Reads WiFi; true when what is shown has to change.
  def poll_wifi
    info = FmrbApp.wifi_info
    ssid = info ? info[:ssid].to_s : ""
    if info && info[:connected]
      state = :connected
      text = info[:ip].to_s
      host = info[:hostname].to_s
      host = "#{host}.local" if host.length > 0
    elsif ssid.length > 0
      state = :connecting
      text = "接続中"
      host = ssid
    else
      state = :off
      text = "未接続"
      host = ""
    end
    key = "#{state}|#{text}|#{host}"
    return false if key == @wifi_key
    @wifi_key = key
    @wifi_state = state
    @wifi_text = text
    @wifi_host = host
    Log.info("stackchan_hello: WiFi #{state} #{text} #{host}")
    true
  end

  # Below the bands, inside the frame.
  def draw_wifi
    top = @h - FOOT_H
    @gfx.fill_rect(1, top, @w - 2, FOOT_H - 1, COL_BG)
    @gfx.set_font(:ja, 16)
    @gfx.draw_text(8, top + 8, "WiFi", COL_DIM)
    @gfx.draw_text(56, top + 8, @wifi_text, @wifi_state == :connected ? COL_OK : COL_WAIT)
    @gfx.set_font(:default)
    @gfx.draw_text(56, top + 34, @wifi_host, COL_FG)
  end

  # Four squares in the title band, the lit one going round clockwise.
  def draw_spinner
    s = 8
    x0 = @w - 26
    y0 = 5
    k = 0
    while k < 4
      x = x0 + (k == 1 || k == 2 ? s + 1 : 0)
      y = y0 + (k >= 2 ? s + 1 : 0)
      @gfx.fill_rect(x, y, s, s, k == @phase ? COL_FG : COL_BG)
      k += 1
    end
  end
end
