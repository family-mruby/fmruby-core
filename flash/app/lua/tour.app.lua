-- tour: hello plus a tour of the main functions, one page at a time --
-- shapes, text (Japanese too), a picture, sprites, tiles, sound (notes, a
-- tune and a voice), files, pointer and keys, and the system side (the
-- app's information, clocks, memory, the clipboard).
-- Every language has this same app with the same screen (the SDK's
-- c/examples/tour is the C one, flash/app/c/tour.app.wasm here), so the
-- languages can be compared line by line; the common specification is the
-- SDK's docs/tour.md.
--
--   click, arrows, 1-9, 0   change page
--   q                       quit
--   the page's own keys are listed at its bottom
--
-- The functions are the app boundary's, generated from the same table as
-- the wasm ones (gfx:..., FmrbApp..., FmrbAudio, FmrbFile, FmrbUart, Log);
-- the system makes the window and runs the loop, the app defines functions.

-- The page is white and the palette is picked for contrast against it
-- (RGB332, RRRGGGBB). 0x01 would be the transparent key: not used.
local PAPER, INK, INK_SUB = 0xFF, 0x00, 0x49
local C_RED, C_GREEN, C_BLUE, C_ORANGE = 0xC0, 0x0C, 0x02, 0xE8
local C_TEAL, C_PANEL, C_SKY = 0x0F, 0xB6, 0x9B
local Y0 = 14 -- the top of a page's body

local CACHE = "/cache/app/tour/"
local PICTURE = "/usr/share/asterism/icon.png"
local SHEET_SRC = "/usr/share/sprites/test/tilesheet.png"
local TUNE_SRC = "/usr/share/music/korobeiniki.fmsq"
local VOICE = "/usr/share/sounds/voice/mahjong/default/pon.wav"
local DIR = "/home/tour"
-- konnichiwa ABC nihongo
local SAMPLE_JA = "\u{3053}\u{3093}\u{306B}\u{3061}\u{306F} ABC \u{65E5}\u{672C}\u{8A9E}"

local P_SHAPES, P_TEXT, P_IMAGE, P_SPRITES, P_TILES = 1, 2, 3, 4, 5
local P_SOUND, P_FILES, P_INPUT, P_SYSTEM, P_SYSTEM_PLUS = 6, 7, 8, 9, 10
local N_PAGES = 10
local PAGES = { "Shapes", "Text", "Image", "Sprites", "Tiles", "Sound", "Files", "Input", "System", "System+" }
local KEYS = {
  "click, arrows, 1-9, 0: pages  q: quit",
  "T: font",
  "I: show / hide the picture",
  "H: hide / show one  P: pause",
  "arrows: pages  q: quit",
  "S B: notes  M: tune  V: voice  X: off",
  "W: append  D: delete count.txt",
  "drag: draw  type  BS: clear",
  "arrows: pages  q: quit",
  "C: clipboard  U: try UART2",
}
local SCALE = { 262, 294, 330, 349, 392, 440, 494, 523 }
local SPRITE_FILES = { "enemy1_a", "enemy1_b", "enemy2_a", "enemy2_b" }
local TILE_MAP = {
  "............",
  "........33..",
  "..0.1...22..",
  "444455554444",
}
local MAX_POINTS = 256

local audio
local page, font_mode = P_SHAPES, 0
local started, second, blink = 0, 0, false
local scale_i, scale_at = 0, 0 -- scale_i: the next note (1..8), 0 when not playing
local note_off_at = { [0] = 0, [1] = 0 }
local img_tried, img, img_shown = false, nil, true
local input = "-" -- the last input
-- sprites
local spr_tried, spr_ok, sprites = false, false, {}
local sx, sy = {}, {}
local dx, dy = { 2, -2, 3, -3 }, { 1, 2, -1, -2 }
local step, paused, hidden0 = 0, false, false
-- tiles
local sheet_tried, sheet = false, nil
-- the tune and the voice
local tune_loaded, tune, voice = false, "stopped", "-"
-- files
local file_last = "-"
-- UART2 (U on page 10)
local uart, uart_refuse = "-", ""
-- input
local pen, pts = false, {} -- pts: {x, y, start}
local typed = ""

local function text(x, y, s, color) gfx:draw_text(x, y, s, color, PAPER) end

-- A label and its value on one row.
local function row(x, vx, y, label, value)
  text(x, y, label, INK_SUB)
  text(vx, y, value, INK)
end

-- ---- page 1: shapes

-- round to the nearest integer, halves away from zero
local function round_i(v)
  if v >= 0 then return math.floor(v + 0.5) end
  return -math.floor(-v + 0.5)
end

-- sin of an angle in degrees: folded into -90..90, then the Taylor series
-- to x^13 (the same small sine in every tour).
local function sin_deg(deg)
  local d = deg % 360 -- 0..359
  if d > 180 then d = d - 360 end -- -179..180
  if d > 90 then d = 180 - d elseif d < -90 then d = -180 - d end
  local x = d * 3.141592653589793 / 180
  local term, sum = x, x
  for n = 1, 6 do
    term = term * -x * x / ((2 * n) * (2 * n + 1))
    sum = sum + term
  end
  return sum
end

local function cos_deg(deg) return sin_deg(deg + 90) end

local function draw_shapes()
  -- left: the filled shapes, 57 x 25, 7 apart
  gfx:fill_rect(10, 22, 57, 25, C_BLUE)
  gfx:fill_round_rect(10, 54, 57, 25, 6, C_TEAL)
  gfx:fill_ellipse(38, 98, 28, 12, C_ORANGE)
  gfx:fill_triangle(10, 142, 66, 142, 38, 118, C_RED)
  -- centre: concentric circles, 8 apart
  local rings = { C_RED, C_ORANGE, C_TEAL, C_BLUE }
  for i = 1, 4 do gfx:draw_circle(114, 82, i * 8, rings[i]) end
  gfx:fill_circle(114, 82, 3, C_RED)
  -- right: a regular hexagon around (190, 82), r 32, pointing up
  local CX, CY, R = 190, 82, 32
  local vx, vy = {}, {}
  for k = 0, 5 do
    local a = -90 + 60 * k
    vx[k] = CX + round_i(R * cos_deg(a))
    vy[k] = CY + round_i(R * sin_deg(a))
  end
  for k = 0, 2 do gfx:draw_line(vx[k], vy[k], vx[k + 3], vy[k + 3], C_TEAL) end
  -- inside, 1 dot clear (truncated, as an integer)
  gfx:draw_circle(CX, CY, math.tointeger(math.floor(R * cos_deg(30))) - 1, C_ORANGE)
  for k = 0, 5 do
    local j = (k + 1) % 6
    gfx:draw_line(vx[k], vy[k], vx[j], vy[j], C_BLUE)
  end
  gfx:fill_circle(CX, CY, 3, C_RED)
end

-- ---- page 2: text

local function draw_text_page()
  local modes = { "default font", "ja font", "mixed (ascii + ja)" }
  text(6, Y0 + 6, modes[font_mode + 1], INK_SUB)
  if font_mode == 0 then
    text(6, Y0 + 20, "ABC abc 123", C_BLUE)
  elseif font_mode == 1 then
    gfx:set_font("ja", 12)
    text(6, Y0 + 20, SAMPLE_JA, C_BLUE)
    gfx:set_font("default")
  else
    gfx:draw_text(6, Y0 + 20, SAMPLE_JA, C_BLUE, PAPER, true)
  end
  local sum = 0
  for i = 1, 10 do sum = sum + i end
  local rows = {
    "language " .. FmrbApp.language(),
    "sum(1..10) = " .. sum,
    "2^16 = " .. (1 << 16),
    "area " .. gfx:area_width() .. "x" .. gfx:area_height(),
    -- a Lua app has no SDK: the interpreter's version stands in for it
    _VERSION,
  }
  for i = 1, 5 do text(6, Y0 + 40 + (i - 1) * 10, rows[i], INK) end
end

-- ---- page 3: a picture

local function draw_image_page()
  if not img_tried then
    img_tried = true
    if gfx:sync_file(PICTURE, CACHE .. "icon.png") then img = gfx:create_image(CACHE .. "icon.png") end
    if not img then Log.warn("tour: no picture from " .. PICTURE) end
  end
  text(6, Y0 + 6, PICTURE, INK_SUB)
  if not img then
    text(6, Y0 + 20, "no picture", C_RED)
    return
  end
  if img_shown then gfx:draw_image(img.id, 6, Y0 + 20, 2.0) end
  text(80, Y0 + 20, "id " .. img.id, INK)
  text(80, Y0 + 32, img.width .. "x" .. img.height .. " px, x2", INK)
  local info = gfx:picture_info(PICTURE)
  local f = "-"
  if info then
    local kinds = { "PNG", "BMP" }
    f = info.bytes .. " B, " .. (kinds[info.format] or "?")
  end
  text(80, Y0 + 44, f, INK)
end

-- ---- page 4: sprites

-- Syncs a picture and reads it into a new sprite image: its id, nil for none.
local function load_sprite(src, name, w, h)
  local dest = CACHE .. name
  if not gfx:sync_file(src, dest) then return nil end
  local ok, id = pcall(function()
    local id = gfx:create_sprite_image(w, h, 0x00, true)
    gfx:load_sprite_image(id, dest)
    return id
  end)
  if ok and id and id > 0 then return id end
  return nil
end

local function setup_sprites()
  spr_tried = true
  local imgs = {}
  for i = 1, 4 do
    local name = SPRITE_FILES[i]
    local id = load_sprite("/usr/share/sprites/shooter/" .. name .. ".png", name .. ".png", 16, 12)
    if not id then
      Log.warn("tour: no sprite " .. name)
      return
    end
    imgs[i] = id
  end
  for k = 0, 3 do
    sx[k] = 16 + 52 * k
    sy[k] = Y0 + 24 + 20 * k
    local frames = (k % 2 == 0) and { imgs[1], imgs[2] } or { imgs[3], imgs[4] }
    local ok, sp = pcall(gfx.create_sprite_instance, gfx, frames, sx[k], sy[k], k)
    if not ok or sp <= 0 then
      Log.warn("tour: cannot place a sprite")
      return
    end
    sprites[k] = sp
  end
  spr_ok = true
end

local function show_sprites(on)
  if not spr_ok then return end
  for k = 0, 3 do gfx:set_sprite_visible(sprites[k], on and not (k == 0 and hidden0)) end
end

local function sprite_status()
  local s = "step " .. step .. (paused and "  paused" or "  moving") ..
            (hidden0 and "  1: hidden  " or "  1: shown  ")
  text(6, Y0 + 124, s, INK)
end

local function draw_sprites()
  if not spr_tried then setup_sprites() end
  if not spr_ok then
    text(6, Y0 + 20, "no sprites", C_RED)
    return
  end
  text(6, Y0 + 4, "4 sprites, 2 frames each", INK_SUB)
  gfx:draw_rect(6, Y0 + 16, 216, 104, INK_SUB)
  sprite_status()
end

-- v moved by d and kept in lo..hi, d turned at an end: the new v and d.
local function bounce(v, d, lo, hi)
  v = v + d
  if v < lo then return lo, -d end
  if v > hi then return hi, -d end
  return v, d
end

local function step_sprites()
  if not spr_ok or paused then return end
  for k = 0, 3 do
    sx[k], dx[k + 1] = bounce(sx[k], dx[k + 1], 7, 205)
    sy[k], dy[k + 1] = bounce(sy[k], dy[k + 1], Y0 + 17, Y0 + 107)
    gfx:move_sprite(sprites[k], sx[k], sy[k])
  end
  step = step + 1
  if step % 4 == 0 then
    for k = 0, 3 do gfx:set_sprite_frame(sprites[k], (step // 4) % 2) end
  end
  sprite_status()
  gfx:present()
end

-- ---- page 5: tiles

-- Tile i of the sheet (4 to a row) at (x, y).
local function tile(i, x, y)
  gfx:draw_tile(sheet, 16 * (i % 4), 16 * (i // 4), 16, 16, x, y)
end

local function draw_tiles()
  if not sheet_tried then
    sheet_tried = true
    sheet = load_sprite(SHEET_SRC, "tiles.png", 64, 32)
    if not sheet then Log.warn("tour: no tiles from " .. SHEET_SRC) end
  end
  if not sheet then
    text(6, Y0 + 20, "no tiles", C_RED)
    return
  end
  text(6, Y0 + 4, "draw_tile, x2: draw_tile_scaled", INK_SUB)
  gfx:fill_rect(6, Y0 + 16, 72, 36, C_PANEL)
  for i = 0, 7 do tile(i, 8 + 18 * (i % 4), Y0 + 18 + 18 * (i // 4)) end
  text(86, Y0 + 18, "tilesheet.png", INK)
  text(86, Y0 + 30, "64x32 px, 8 tiles", INK)
  text(86, Y0 + 42, "a 12x4 map below", INK)
  gfx:draw_tile_scaled_raw(sheet, 0, 0, 16, 16, 192, Y0 + 16, 2, 0, 0, 0, 0)
  gfx:fill_rect(18, Y0 + 58, 192, 64, C_SKY)
  for r = 1, 4 do
    local line = TILE_MAP[r]
    for c = 1, #line do
      local ch = line:byte(c)
      if ch ~= 46 then tile(ch - 48, 18 + 16 * (c - 1), Y0 + 58 + 16 * (r - 1)) end -- 46 '.', 48 '0'
    end
  end
end

-- ---- page 6: sound

local function draw_sound()
  local rows = {
    "S: a scale on pulse 1", "B: a beep on pulse 2", "M: korobeiniki (FMSQ) on / off",
    "V: a voice (WAV)", "X: stop it all", "", "tune   " .. tune, "voice  " .. voice,
  }
  for i = 1, 8 do text(6, Y0 + 6 + (i - 1) * 12, rows[i], INK) end
  text(6, Y0 + 114, "notes end by the clock", INK_SUB)
end

-- A note sounds until it is switched off, so its end is booked by the clock
-- (frames stretch when drawing is slow).
local function note(ch, freq, ms, volume)
  audio:note_on_raw(ch, freq, volume, 2, 0)
  note_off_at[ch] = FmrbApp.uptime_ms() + ms
end

local function silence()
  for ch = 0, 1 do
    audio:note_off(ch)
    note_off_at[ch] = 0
  end
  scale_i = 0
end

local function tick_sound(now)
  for ch = 0, 1 do
    if note_off_at[ch] ~= 0 and note_off_at[ch] <= now then
      audio:note_off(ch)
      note_off_at[ch] = 0
    end
  end
  if scale_i > 0 and now >= scale_at then
    if scale_i > #SCALE then
      scale_i = 0
      return
    end
    note(0, SCALE[scale_i], 150, 12)
    scale_i = scale_i + 1
    scale_at = now + 200
  end
end

-- the tune and the voice

local function stop_tune()
  if tune == "playing" then
    audio:stop()
    tune = "stopped"
  end
end

local function toggle_tune()
  if tune == "playing" then
    stop_tune()
    return
  end
  if not tune_loaded then
    tune_loaded = gfx:sync_file(TUNE_SRC, CACHE .. "tune.fmsq") and
                  pcall(audio.load_fmsq_file, audio, 0, CACHE .. "tune.fmsq")
    if not tune_loaded then
      Log.warn("tour: cannot load " .. TUNE_SRC)
      tune = "cannot load"
      return
    end
  end
  audio:play_slot_raw(0, FmrbAudio.MAIN)
  tune = "playing"
end

local function play_voice()
  local ok, played = pcall(audio.play_wav, audio, VOICE)
  if not ok then voice = "failed"
  elseif played then voice = "played"
  else voice = "not on this machine" end
end

-- ---- page 7: files

local function setup_files()
  FmrbFile.mkdir(DIR)
  FmrbFile.write(DIR .. "/hello.txt", "hello from the tour")
end

local function clean_files()
  FmrbFile.delete(DIR .. "/count.txt")
  FmrbFile.delete(DIR .. "/hello.txt")
  FmrbFile.delete(DIR)
end

local function draw_files()
  local labels = { "dir", "wrote", "read", "count", "list", "free", "last" }
  local v = {}
  v[1] = DIR .. "/"
  local size = FmrbFile.size(DIR .. "/hello.txt")
  v[2] = size and ("hello.txt, " .. size .. " B") or "-"
  v[3] = FmrbFile.read(DIR .. "/hello.txt") or "-"
  local data = FmrbFile.read(DIR .. "/count.txt") or ""
  local _, lines = data:gsub("\n", "")
  v[4] = lines .. " lines"
  v[5] = table.concat(FmrbFile.list(DIR) or {}, " ")
  local free = FmrbFile.free_bytes(DIR)
  v[6] = free and ((free // 1024) .. " KB") or "-"
  v[7] = file_last
  for i = 1, 7 do row(6, 58, Y0 + 6 + (i - 1) * 11, labels[i], v[i]) end
  text(6, Y0 + 86, "all removed when you leave the page", INK_SUB)
end

local function file_key(sc)
  if sc == 0x1A then -- W
    FmrbFile.append(DIR .. "/count.txt", "w\n")
    file_last = "appended"
  elseif sc == 0x07 then -- D
    file_last = FmrbFile.delete(DIR .. "/count.txt") and "deleted count.txt" or "no count.txt"
  end
end

-- ---- page 8: input

local function in_pad(x, y) return x > 6 and x < 221 and y > Y0 + 16 and y < Y0 + 99 end

local function clamp(v, lo, hi)
  if v < lo then return lo end
  if v > hi then return hi end
  return v
end

local function draw_input()
  text(6, Y0 + 4, "drag inside the box to draw", INK_SUB)
  gfx:draw_rect(6, Y0 + 16, 216, 84, INK_SUB)
  for i = 1, #pts do
    local p = pts[i]
    if p[3] then
      gfx:set_pixel(p[1], p[2], C_BLUE)
    else
      local q = pts[i - 1]
      gfx:draw_line(q[1], q[2], p[1], p[2], C_BLUE)
    end
  end
  row(6, 42, Y0 + 106, "typed", typed)
  row(6, 42, Y0 + 118, "last", input)
end

-- Keeps a point of the stroke (the first one starts it) and draws the line
-- to it.
local function add_point(x, y, start)
  if #pts >= MAX_POINTS then return end
  x = clamp(x, 7, 220)
  y = clamp(y, Y0 + 17, Y0 + 98)
  pts[#pts + 1] = { x, y, start }
  if start then
    gfx:set_pixel(x, y, C_BLUE)
  else
    local q = pts[#pts - 1]
    gfx:draw_line(q[1], q[2], x, y, C_BLUE)
  end
  gfx:present()
end

local function type_char(c)
  typed = typed .. string.char(c)
  if #typed > 30 then typed = typed:sub(-30) end -- keep the last 30
end

-- ---- page 9: the system side

local function two(n) return string.format("%02d", n) end

local function draw_system()
  local labels = { "name", "pid", "platform", "language", "uptime", "clock", "memory", "toml" }
  local v = {}
  v[1] = FmrbApp.name()
  v[2] = tostring(FmrbApp.pid())
  v[3] = FmrbApp.platform()
  v[4] = FmrbApp.language()
  v[5] = ((FmrbApp.uptime_ms() - started) // 1000) .. " s"
  local c = FmrbApp.wallclock()
  v[6] = c and (two(c.hour) .. ":" .. two(c.minute) .. ":" .. two(c.second)) or "-"
  local m = FmrbApp.sys_pool_info()
  v[7] = ((m and m.free or 0) // 1024) .. " KB free"
  -- the .app.toml next to the .app.lua this app was started from
  local path = FmrbApp.script_path()
  local base = path:match("^(.*)%.[^./]*$")
  local size = base and FmrbFile.size(base .. ".toml")
  v[8] = size and (size .. " B") or "-"
  for i = 1, 8 do row(6, 86, Y0 + 6 + (i - 1) * 11, labels[i], v[i]) end
  if blink then gfx:fill_circle(gfx:area_width() - 10, Y0 + 8, 3, C_GREEN) end
end

-- ---- page 10: the clipboard, the clock, the app's wasm numbers

local function sys_y(i) return Y0 + 6 + i * 11 end

-- Why FmrbUart.open did not open, in a few words (its answer: the low byte
-- is the reason, the next one the pin, 1 TX or 2 RX). The same words as the
-- SDK's thin layer.
local function uart_refusal(r)
  local tx = (r >> 8) == 1
  local pin = tx and "TX" or "RX"
  local code = r & 255
  if code == 0 then return "opened" end
  if code == 1 then return "no such UART on this board" end
  if code == 2 then return pin .. " pin does not exist on this board" end
  if code == 3 then return "give a TX pin, an RX pin or both" end
  if code == 4 then return "TX and RX are the same pin" end
  if code == 5 then return "baudrate must be from 300 to 5000000" end
  if code == 6 then return "invalid format (data bits 5-8, stop bits 1 or 2, parity 0-2)" end
  if code == 7 then return "rx buffer size must be a power of two from 16 to 16384" end
  if code == 8 then return "the UART is used by the system" end
  if code == 9 then return "the UART is in use by another app" end
  if code == 10 then
    if (r >> 8) == 0 then return "the UART is used by the MIDI serial output" end
    return pin .. " pin is used by the MIDI serial output"
  end
  if code == 11 then return pin .. " pin is used by the system" end
  if code == 12 then return pin .. " pin is input only" end
  if code == 13 then return pin .. " pin is in use by another app or driver" end
  if code == 15 then return "not available in this environment" end
  return "the UART could not be opened"
end

local function draw_system_plus()
  local clip = FmrbApp.clipboard(20)
  clip = clip:match("^[^\n]*")
  text(6, sys_y(0), "clipboard", INK_SUB)
  if clip ~= "" then gfx:draw_text(70, sys_y(0), clip, INK, PAPER, true)
  else text(70, sys_y(0), "(empty)", INK) end
  row(6, 70, sys_y(1), "changes", tostring(FmrbApp.clipboard_gen()))
  text(6, sys_y(2), "wallclock", INK_SUB)
  if not gfx:draw_wallclock(70, sys_y(2), INK, PAPER) then text(70, sys_y(2), "-", INK) end
  local labels = { "memory", "binary", "hooks", "last hook", "wasm apps", "frames" }
  local v = { "-", "-", "-", "-", "-", "-" }
  -- a Lua app is not a wasm one: its own wasm numbers answer none
  local a = FmrbApp.wasm_app_stats(FmrbApp.pid())
  if a then
    v[1] = a.pages .. " pages, max " .. a.max_pages
    v[2] = a.binary_size .. " B"
    v[3] = a.calls .. " calls"
    v[4] = a.hook_us .. " us, max " .. a.hook_max_us
  end
  local w = FmrbApp.wasm_stats()
  if w then v[5] = w.apps .. ", pool " .. (w.pool_used // 1024) .. " KB" end
  local gs = FmrbApp.gfx_stats()
  if gs then v[6] = tostring(gs.presents) end
  for i = 1, 6 do row(6, 70, sys_y(i + 2), labels[i], v[i]) end
  local units = {}
  local mask = FmrbUart.unit_mask()
  for u = 0, 9 do
    if mask & (1 << u) ~= 0 then units[#units + 1] = tostring(u) end
  end
  row(6, 70, sys_y(9), "uart units", #units > 0 and table.concat(units, " ") or "none")
  row(6, 70, sys_y(10), "UART2", uart)
  if uart == "refused" then text(6, sys_y(11), uart_refuse, INK_SUB) end
end

-- Opens UART2 on pins 47 (TX) and 48 (RX), sends a line and reads it back
-- (the sim's UART is a loopback), then closes it; when it does not open,
-- the reason is kept to be shown.
local function try_uart()
  local r = FmrbUart.open(2, 47, 48, 115200, 8, 1, 0, 4096)
  if r ~= 0 then
    uart = "refused"
    uart_refuse = uart_refusal(r)
  else
    FmrbUart.write(2, "tour\n")
    local line = FmrbUart.read_line(2)
    uart = (line == "tour\n") and "echo tour" or "sent, no echo"
    FmrbUart.close(2)
  end
  Log.info("tour: UART2 " .. uart)
end

-- ---- the page frame

local DRAW = {
  draw_shapes, draw_text_page, draw_image_page, draw_sprites, draw_tiles,
  draw_sound, draw_files, draw_input, draw_system, draw_system_plus,
}

local function draw()
  local w, h = gfx:area_width(), gfx:area_height()
  gfx:fill_rect(0, 0, w, h, PAPER)
  text(4, 2, page .. "/10 " .. PAGES[page], INK)
  DRAW[page]()
  text(4, h - 10, KEYS[page], INK_SUB)
  gfx:present()
end

-- Leaves the page shown, then enters p.
local function set_page(p)
  if page == P_SPRITES then show_sprites(false)
  elseif page == P_SOUND then stop_tune()
  elseif page == P_FILES then clean_files() end
  page = p
  Log.info("tour: page " .. PAGES[p])
  if p == P_SPRITES then
    show_sprites(true)
  elseif p == P_FILES then
    setup_files()
    file_last = "-"
  end
  draw()
end

-- ---- the hooks

function on_create()
  audio = FmrbAudio.new()
  started = FmrbApp.uptime_ms()
  Log.info("tour: started on " .. FmrbApp.platform())
  draw()
end

function on_destroy()
  audio:note_off(0)
  audio:note_off(1)
  audio:stop()
  clean_files()
  if img then gfx:delete_image(img.id) end
  gfx:delete_all_sprites()
  Log.info("tour: bye")
end

function on_update()
  local now = FmrbApp.uptime_ms()
  tick_sound(now)
  local b = ((now - started) // 500) % 2 == 0
  if b ~= blink then
    blink = b
    if page == P_SYSTEM then draw() end
  end
  if page == P_SPRITES then step_sprites() end
  if now // 1000 ~= second then
    second = now // 1000
    if page == P_SYSTEM_PLUS then draw() end
  end
  return 100
end

local function key(ev)
  local sc = ev.scancode
  if ev.character == 113 then -- q
    FmrbApp.stop()
    return
  end
  if sc == 0x4F then set_page(page % N_PAGES + 1) return end                  -- right
  if sc == 0x50 then set_page((page + N_PAGES - 2) % N_PAGES + 1) return end -- left
  if sc >= 0x1E and sc <= 0x26 then set_page(sc - 0x1E + 1) return end       -- 1-9
  if sc == 0x27 then set_page(10) return end                                  -- 0
  if page == P_TEXT then
    if sc == 0x17 then font_mode = (font_mode + 1) % 3 end -- T
  elseif page == P_IMAGE then
    if sc == 0x0C then img_shown = not img_shown end -- I
  elseif page == P_SPRITES then
    if sc == 0x0B and spr_ok then -- H
      hidden0 = not hidden0
      gfx:set_sprite_visible(sprites[0], not hidden0)
    elseif sc == 0x13 then -- P
      paused = not paused
    end
  elseif page == P_SOUND then
    if sc == 0x16 then scale_i = 1; scale_at = FmrbApp.uptime_ms() -- S
    elseif sc == 0x05 then note(1, 988, 90, 14)                    -- B
    elseif sc == 0x10 then toggle_tune()                           -- M
    elseif sc == 0x19 then play_voice()                            -- V
    elseif sc == 0x1B then silence(); stop_tune() end              -- X
  elseif page == P_FILES then
    file_key(sc)
  elseif page == P_INPUT then
    if sc == 0x2A then -- backspace
      typed = ""
      pts = {}
    elseif ev.character >= 32 and ev.character < 127 then
      type_char(ev.character)
    end
  elseif page == P_SYSTEM_PLUS then
    if sc == 0x06 then FmrbApp.set_clipboard("copied by the tour") -- C
    elseif sc == 0x18 then try_uart() end                          -- U
  end
  draw()
end

function on_event(ev)
  local t = ev.type
  if t == "mouse_down" then
    if ev.button == 1 and page == P_INPUT and in_pad(ev.x, ev.y) then
      pen = true
      add_point(ev.x, ev.y, true)
    end
  elseif t == "mouse_move" then
    if pen then add_point(ev.x, ev.y, false) end
  elseif t == "mouse_up" then
    if ev.button ~= 1 then return end
    input = "click " .. ev.x .. "," .. ev.y
    if pen then
      pen = false
      draw()
      return
    end
    set_page(page % N_PAGES + 1)
  elseif t == "key_down" then
    local c = ev.character
    if c > 32 and c < 127 then input = "key " .. string.char(c)
    else input = "key code " .. ev.keycode end
    key(ev)
  end
end
