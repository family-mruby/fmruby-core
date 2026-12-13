# tour: hello plus a tour of the main functions, one page at a time --
# shapes, text (Japanese too), a picture, sprites, tiles, sound (notes, a
# tune and a voice), files, pointer and keys, and the system side (the app's
# information, clocks, memory, the clipboard).
# Every language has this same app with the same screen (the SDK's
# c/examples/tour is the C one, flash/app/c/tour.app.wasm here), so the
# languages can be compared line by line; the common specification is the
# SDK's docs/tour.md.
#
#   click, arrows, 1-9, 0   change page
#   q                       quit
#   the page's own keys are listed at its bottom
#
# Written the way any app is: subclass FmrbApp, override the lifecycle
# methods, instantiate and start. The framework classes (FmrbApp, FmrbGfx,
# FmrbAudio, FmrbFile, FmrbUart, Log) are already in this namespace.

import sys

# The page is white and the palette is picked for contrast against it
# (RGB332, RRRGGGBB). 0x01 would be the transparent key: not used.
PAPER = 0xFF
INK = 0x00
INK_SUB = 0x49
C_RED = 0xC0
C_GREEN = 0x0C
C_BLUE = 0x02
C_ORANGE = 0xE8
C_TEAL = 0x0F
C_PANEL = 0xB6
C_SKY = 0x9B
Y0 = 14  # the top of a page's body

CACHE = "/cache/app/tour/"
PICTURE = "/usr/share/asterism/icon.png"
SHEET_SRC = "/usr/share/sprites/test/tilesheet.png"
TUNE_SRC = "/usr/share/music/korobeiniki.fmsq"
VOICE = "/usr/share/sounds/voice/mahjong/default/pon.wav"
DIR = "/home/tour"
# konnichiwa ABC nihongo, in UTF-8 (a str here is bytes: \x gives one byte)
SAMPLE_JA = ("\xe3\x81\x93\xe3\x82\x93\xe3\x81\xab\xe3\x81\xa1\xe3\x81\xaf ABC "
             "\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e")

P_SHAPES, P_TEXT, P_IMAGE, P_SPRITES, P_TILES = 0, 1, 2, 3, 4
P_SOUND, P_FILES, P_INPUT, P_SYSTEM, P_SYSTEM_PLUS = 5, 6, 7, 8, 9
N_PAGES = 10
PAGES = ("Shapes", "Text", "Image", "Sprites", "Tiles", "Sound", "Files", "Input",
         "System", "System+")
KEYS = (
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
)
SCALE = (262, 294, 330, 349, 392, 440, 494, 523)
SPRITE_FILES = ("enemy1_a", "enemy1_b", "enemy2_a", "enemy2_b")
TILE_MAP = (
    "............",
    "........33..",
    "..0.1...22..",
    "444455554444",
)
TUNE_STATES = ("stopped", "playing", "cannot load")
VOICE_STATES = ("-", "played", "not on this machine", "failed")
FILE_STATES = ("-", "appended", "deleted count.txt", "no count.txt")
TUNE_STOPPED, TUNE_PLAYING, TUNE_CANNOT_LOAD = 0, 1, 2
MAX_POINTS = 256


# round to the nearest integer, halves away from zero
def round_i(v):
    return int(v + 0.5) if v >= 0 else -int(-v + 0.5)


# sin of an angle in degrees: folded into -90..90, then the Taylor series to
# x^13 (the same small sine in every tour).
def sin_deg(deg):
    d = deg % 360               # 0..359
    if d > 180:
        d -= 360                # -179..180
    if d > 90:
        d = 180 - d
    elif d < -90:
        d = -180 - d
    x = d * 3.141592653589793 / 180
    term = x
    total = x
    for n in range(1, 7):
        term *= -x * x / ((2 * n) * (2 * n + 1))
        total += term
    return total


def cos_deg(deg):
    return sin_deg(deg + 90)


# Why FmrbUart.open did not open, in a few words (its answer: the low byte is
# the reason, the next one the pin, 1 TX or 2 RX). The same words as the SDK's
# thin layer.
def uart_refusal(r):
    pin = "TX" if (r >> 8) == 1 else "RX"
    code = r & 255
    words = {
        0: "opened",
        1: "no such UART on this board",
        2: pin + " pin does not exist on this board",
        3: "give a TX pin, an RX pin or both",
        4: "TX and RX are the same pin",
        5: "baudrate must be from 300 to 5000000",
        6: "invalid format (data bits 5-8, stop bits 1 or 2, parity 0-2)",
        7: "rx buffer size must be a power of two from 16 to 16384",
        8: "the UART is used by the system",
        9: "the UART is in use by another app",
        10: ("the UART is used by the MIDI serial output" if (r >> 8) == 0
             else pin + " pin is used by the MIDI serial output"),
        11: pin + " pin is used by the system",
        12: pin + " pin is input only",
        13: pin + " pin is in use by another app or driver",
        15: "not available in this environment",
    }
    return words.get(code, "the UART could not be opened")


def two(n):
    return ("0" if n < 10 else "") + str(n)


# The interpreter's version: a Python app has no SDK, so this stands in for
# the SDK's version on the Text page.
def runtime_version():
    try:
        v = sys.implementation.version
        return "MicroPython " + str(v[0]) + "." + str(v[1]) + "." + str(v[2])
    except Exception:
        return "MicroPython"


class TourApp(FmrbApp):
    def on_create(self):
        self.audio = FmrbAudio(self)
        self.page = P_SHAPES
        self.font_mode = 0
        self.started = FmrbApp.uptime_ms()
        self.second = 0
        self.blink = False
        self.scale_i = -1
        self.scale_at = 0
        self.note_off_at = [0, 0]
        self.img_tried = False
        self.img = None
        self.img_shown = True
        self.input = "-"            # the last input
        # sprites
        self.spr_tried = False
        self.spr_ok = False
        self.sprites = [0, 0, 0, 0]
        self.sx = [0, 0, 0, 0]
        self.sy = [0, 0, 0, 0]
        self.dx = [2, -2, 3, -3]
        self.dy = [1, 2, -1, -2]
        self.step = 0
        self.paused = False
        self.hidden0 = False
        # tiles
        self.sheet_tried = False
        self.sheet = 0              # the sprite image, 0 for none
        # the tune and the voice
        self.tune_loaded = False
        self.tune = TUNE_STOPPED
        self.voice = 0
        # files
        self.file_last = 0
        # UART2 (U on page 10)
        self.uart = "-"
        self.uart_refuse = ""
        # input
        self.pen = False
        self.pts = []               # (x, y, start)
        self.typed = ""
        Log.info("tour: started on " + self.platform)
        self.draw_window_frame()    # a Python app draws its own frame, once
        self.draw()

    def text(self, x, y, s, color):
        self.gfx.draw_text(x, y, s, color, PAPER)

    # A label and its value on one row.
    def row(self, x, vx, y, label, value):
        self.text(x, y, label, INK_SUB)
        self.text(vx, y, value, INK)

    # ---- page 1: shapes

    def draw_shapes(self):
        g = self.gfx
        # left: the filled shapes, 57 x 25, 7 apart
        g.fill_rect(10, 22, 57, 25, C_BLUE)
        g.fill_round_rect(10, 54, 57, 25, 6, C_TEAL)
        g.fill_ellipse(38, 98, 28, 12, C_ORANGE)
        g.fill_triangle(10, 142, 66, 142, 38, 118, C_RED)
        # centre: concentric circles, 8 apart
        rings = (C_RED, C_ORANGE, C_TEAL, C_BLUE)
        for i in range(4):
            g.draw_circle(114, 82, (i + 1) * 8, rings[i])
        g.fill_circle(114, 82, 3, C_RED)
        # right: a regular hexagon around (190, 82), r 32, pointing up
        cx, cy, r = 190, 82, 32
        vx = [cx + round_i(r * cos_deg(-90 + 60 * k)) for k in range(6)]
        vy = [cy + round_i(r * sin_deg(-90 + 60 * k)) for k in range(6)]
        for k in range(3):
            g.draw_line(vx[k], vy[k], vx[k + 3], vy[k + 3], C_TEAL)
        g.draw_circle(cx, cy, int(r * cos_deg(30)) - 1, C_ORANGE)  # inside, 1 dot clear
        for k in range(6):
            j = (k + 1) % 6
            g.draw_line(vx[k], vy[k], vx[j], vy[j], C_BLUE)
        g.fill_circle(cx, cy, 3, C_RED)

    # ---- page 2: text

    def draw_text_page(self):
        g = self.gfx
        modes = ("default font", "ja font", "mixed (ascii + ja)")
        self.text(6, Y0 + 6, modes[self.font_mode], INK_SUB)
        if self.font_mode == 0:
            self.text(6, Y0 + 20, "ABC abc 123", C_BLUE)
        elif self.font_mode == 1:
            g.set_font(FmrbGfx.FONT_JA, 12)
            self.text(6, Y0 + 20, SAMPLE_JA, C_BLUE)
            g.set_font(FmrbGfx.FONT_DEFAULT)
        else:
            g.draw_text(6, Y0 + 20, SAMPLE_JA, C_BLUE, PAPER, True)
        total = 0
        for i in range(1, 11):
            total += i
        rows = (
            "language " + FmrbApp.language(),
            "sum(1..10) = " + str(total),
            "2^16 = " + str(1 << 16),
            "area " + str(g.area_width) + "x" + str(g.area_height),
            runtime_version(),
        )
        for i in range(5):
            self.text(6, Y0 + 40 + i * 10, rows[i], INK)

    # ---- page 3: a picture

    def draw_image(self):
        g = self.gfx
        if not self.img_tried:
            self.img_tried = True
            if g.sync_file(PICTURE, CACHE + "icon.png"):
                self.img = g.create_image(CACHE + "icon.png")
            if not self.img:
                Log.warn("tour: no picture from " + PICTURE)
        self.text(6, Y0 + 6, PICTURE, INK_SUB)
        img = self.img
        if not img:
            self.text(6, Y0 + 20, "no picture", C_RED)
            return
        if self.img_shown:
            g.draw_image(img["id"], 6, Y0 + 20, 2.0)
        self.text(80, Y0 + 20, "id " + str(img["id"]), INK)
        self.text(80, Y0 + 32, str(img["width"]) + "x" + str(img["height"]) + " px, x2", INK)
        info = g.picture_info(PICTURE)
        if info:
            kind = {1: "PNG", 2: "BMP"}.get(info["format"], "?")
            f = str(info["bytes"]) + " B, " + kind
        else:
            f = "-"
        self.text(80, Y0 + 44, f, INK)

    # ---- page 4: sprites

    # Syncs a picture and reads it into a new sprite image: its id, 0 for none.
    def load_sprite(self, src, name, w, h):
        g = self.gfx
        dest = CACHE + name
        if not g.sync_file(src, dest):
            return 0
        try:
            sid = g.create_sprite_image(w, h, 0x00, True)
            g.load_sprite_image(sid, dest)
            return sid
        except Exception:
            return 0

    def setup_sprites(self):
        self.spr_tried = True
        imgs = []
        for name in SPRITE_FILES:
            sid = self.load_sprite("/usr/share/sprites/shooter/" + name + ".png",
                                   name + ".png", 16, 12)
            if not sid:
                Log.warn("tour: no sprite " + name)
                return
            imgs.append(sid)
        for k in range(4):
            self.sx[k] = 16 + 52 * k
            self.sy[k] = Y0 + 24 + 20 * k
            frames = imgs[2:4] if k % 2 else imgs[0:2]
            try:
                sp = self.gfx.create_sprite_instance(frames, self.sx[k], self.sy[k], k)
            except Exception:
                sp = 0
            if sp <= 0:
                Log.warn("tour: cannot place a sprite")
                return
            self.sprites[k] = sp
        self.spr_ok = True

    def show_sprites(self, on):
        if not self.spr_ok:
            return
        for k in range(4):
            self.gfx.set_sprite_visible(self.sprites[k], on and not (k == 0 and self.hidden0))

    def sprite_status(self):
        s = ("step " + str(self.step) + ("  paused" if self.paused else "  moving") +
             ("  1: hidden  " if self.hidden0 else "  1: shown  "))
        self.text(6, Y0 + 124, s, INK)

    def draw_sprites(self):
        if not self.spr_tried:
            self.setup_sprites()
        if not self.spr_ok:
            self.text(6, Y0 + 20, "no sprites", C_RED)
            return
        self.text(6, Y0 + 4, "4 sprites, 2 frames each", INK_SUB)
        self.gfx.draw_rect(6, Y0 + 16, 216, 104, INK_SUB)
        self.sprite_status()

    def step_sprites(self):
        if not self.spr_ok or self.paused:
            return
        g = self.gfx
        for k in range(4):
            self.sx[k], self.dx[k] = bounce(self.sx[k], self.dx[k], 7, 205)
            self.sy[k], self.dy[k] = bounce(self.sy[k], self.dy[k], Y0 + 17, Y0 + 107)
            g.move_sprite(self.sprites[k], self.sx[k], self.sy[k])
        self.step += 1
        if self.step % 4 == 0:
            for k in range(4):
                g.set_sprite_frame(self.sprites[k], self.step // 4 % 2)
        self.sprite_status()
        g.present()

    # ---- page 5: tiles

    # Tile i of the sheet (4 to a row) at (x, y).
    def tile(self, i, x, y):
        self.gfx.draw_tile(self.sheet, 16 * (i % 4), 16 * (i // 4), 16, 16, x, y)

    def draw_tiles(self):
        g = self.gfx
        if not self.sheet_tried:
            self.sheet_tried = True
            self.sheet = self.load_sprite(SHEET_SRC, "tiles.png", 64, 32)
            if not self.sheet:
                Log.warn("tour: no tiles from " + SHEET_SRC)
        if not self.sheet:
            self.text(6, Y0 + 20, "no tiles", C_RED)
            return
        self.text(6, Y0 + 4, "draw_tile, x2: draw_tile_scaled", INK_SUB)
        g.fill_rect(6, Y0 + 16, 72, 36, C_PANEL)
        for i in range(8):
            self.tile(i, 8 + 18 * (i % 4), Y0 + 18 + 18 * (i // 4))
        self.text(86, Y0 + 18, "tilesheet.png", INK)
        self.text(86, Y0 + 30, "64x32 px, 8 tiles", INK)
        self.text(86, Y0 + 42, "a 12x4 map below", INK)
        g.draw_tile_scaled_raw(self.sheet, 0, 0, 16, 16, 192, Y0 + 16, 2, 0, 0, 0, 0)
        g.fill_rect(18, Y0 + 58, 192, 64, C_SKY)
        for r in range(4):
            line = TILE_MAP[r]
            for c in range(len(line)):
                if line[c] != ".":
                    self.tile(ord(line[c]) - 48, 18 + 16 * c, Y0 + 58 + 16 * r)

    # ---- page 6: sound

    def draw_sound(self):
        rows = ("S: a scale on pulse 1", "B: a beep on pulse 2",
                "M: korobeiniki (FMSQ) on / off", "V: a voice (WAV)", "X: stop it all", "",
                "tune   " + TUNE_STATES[self.tune], "voice  " + VOICE_STATES[self.voice])
        for i in range(8):
            self.text(6, Y0 + 6 + i * 12, rows[i], INK)
        self.text(6, Y0 + 114, "notes end by the clock", INK_SUB)

    # A note sounds until it is switched off, so its end is booked by the
    # clock (frames stretch when drawing is slow).
    def note(self, ch, freq, ms, volume):
        self.audio.note_on_raw(ch, freq, volume, 2, 0)
        self.note_off_at[ch] = FmrbApp.uptime_ms() + ms

    def silence(self):
        for ch in range(2):
            self.audio.note_off(ch)
            self.note_off_at[ch] = 0
        self.scale_i = -1

    def tick_sound(self, now):
        for ch in range(2):
            if self.note_off_at[ch] != 0 and self.note_off_at[ch] <= now:
                self.audio.note_off(ch)
                self.note_off_at[ch] = 0
        if self.scale_i >= 0 and now >= self.scale_at:
            if self.scale_i >= len(SCALE):
                self.scale_i = -1
                return
            self.note(0, SCALE[self.scale_i], 150, 12)
            self.scale_i += 1
            self.scale_at = now + 200

    # the tune and the voice

    def stop_tune(self):
        if self.tune == TUNE_PLAYING:
            self.audio.stop()
            self.tune = TUNE_STOPPED

    def toggle_tune(self):
        if self.tune == TUNE_PLAYING:
            self.stop_tune()
            return
        if not self.tune_loaded:
            try:
                self.tune_loaded = bool(self.gfx.sync_file(TUNE_SRC, CACHE + "tune.fmsq"))
                if self.tune_loaded:
                    self.audio.load_fmsq_file(0, CACHE + "tune.fmsq")
            except Exception:
                self.tune_loaded = False
            if not self.tune_loaded:
                Log.warn("tour: cannot load " + TUNE_SRC)
                self.tune = TUNE_CANNOT_LOAD
                return
        self.audio.play_slot_raw(0, FmrbAudio.MAIN)
        self.tune = TUNE_PLAYING

    def play_voice(self):
        try:
            self.voice = 1 if self.audio.play_wav(VOICE) else 2
        except Exception:
            self.voice = 3

    # ---- page 7: files

    def setup_files(self):
        FmrbFile.mkdir(DIR)
        FmrbFile.write(DIR + "/hello.txt", "hello from the tour")

    def clean_files(self):
        FmrbFile.delete(DIR + "/count.txt")
        FmrbFile.delete(DIR + "/hello.txt")
        FmrbFile.delete(DIR)

    def draw_files(self):
        labels = ("dir", "wrote", "read", "count", "list", "free", "last")
        size = FmrbFile.size(DIR + "/hello.txt")
        hello = FmrbFile.read(DIR + "/hello.txt")
        count = FmrbFile.read(DIR + "/count.txt") or b""
        names = FmrbFile.list(DIR) or []
        free = FmrbFile.free_bytes(DIR)
        v = (
            DIR + "/",
            "-" if size is None else "hello.txt, " + str(size) + " B",
            "-" if hello is None else hello.decode(),
            str(count.count(b"\n")) + " lines",
            " ".join(names),
            "-" if free is None else str(free // 1024) + " KB",
            FILE_STATES[self.file_last],
        )
        for i in range(7):
            self.row(6, 58, Y0 + 6 + i * 11, labels[i], v[i])
        self.text(6, Y0 + 86, "all removed when you leave the page", INK_SUB)

    def file_key(self, sc):
        if sc == 0x1A:                                  # W
            FmrbFile.append(DIR + "/count.txt", "w\n")
            self.file_last = 1
        elif sc == 0x07:                                # D
            self.file_last = 2 if FmrbFile.delete(DIR + "/count.txt") else 3

    # ---- page 8: input

    def draw_input(self):
        g = self.gfx
        self.text(6, Y0 + 4, "drag inside the box to draw", INK_SUB)
        g.draw_rect(6, Y0 + 16, 216, 84, INK_SUB)
        pts = self.pts
        for i in range(len(pts)):
            x, y, start = pts[i]
            if start:
                g.set_pixel(x, y, C_BLUE)
            else:
                g.draw_line(pts[i - 1][0], pts[i - 1][1], x, y, C_BLUE)
        self.row(6, 42, Y0 + 106, "typed", self.typed)
        self.row(6, 42, Y0 + 118, "last", self.input)

    # Keeps a point of the stroke (the first one starts it) and draws the
    # line to it.
    def add_point(self, x, y, start):
        pts = self.pts
        if len(pts) >= MAX_POINTS:
            return
        x = clamp(x, 7, 220)
        y = clamp(y, Y0 + 17, Y0 + 98)
        pts.append((x, y, start))
        if start:
            self.gfx.set_pixel(x, y, C_BLUE)
        else:
            self.gfx.draw_line(pts[-2][0], pts[-2][1], x, y, C_BLUE)
        self.gfx.present()

    # ---- page 9: the system side

    def draw_system(self):
        labels = ("name", "pid", "platform", "language", "uptime", "clock", "memory", "toml")
        c = FmrbApp.wallclock()
        m = FmrbApp.sys_pool_info()
        # the .app.toml next to the .app.py this app was started from
        path = FmrbApp.script_path()
        dot = path.rfind(".")
        size = FmrbFile.size(path[:dot] + ".toml") if dot > 0 else None
        v = (
            self.name,
            str(FmrbApp.pid()),
            self.platform,
            FmrbApp.language(),
            str((FmrbApp.uptime_ms() - self.started) // 1000) + " s",
            "-" if c is None else two(c["hour"]) + ":" + two(c["minute"]) + ":" + two(c["second"]),
            str((m["free"] if m else 0) // 1024) + " KB free",
            "-" if size is None else str(size) + " B",
        )
        for i in range(8):
            self.row(6, 86, Y0 + 6 + i * 11, labels[i], v[i])
        if self.blink:
            self.gfx.fill_circle(self.gfx.area_width - 10, Y0 + 8, 3, C_GREEN)

    # ---- page 10: the clipboard, the clock, the app's wasm numbers

    def draw_system_plus(self):
        g = self.gfx

        def y(i):
            return Y0 + 6 + i * 11

        clip = FmrbApp.clipboard(20).split("\n")[0]
        self.text(6, y(0), "clipboard", INK_SUB)
        if clip:
            g.draw_text(70, y(0), clip, INK, PAPER, True)
        else:
            self.text(70, y(0), "(empty)", INK)
        self.row(6, 70, y(1), "changes", str(FmrbApp.clipboard_gen()))
        self.text(6, y(2), "wallclock", INK_SUB)
        if not g.draw_wallclock(70, y(2), INK, PAPER):
            self.text(70, y(2), "-", INK)
        labels = ("memory", "binary", "hooks", "last hook", "wasm apps", "frames")
        v = ["-", "-", "-", "-", "-", "-"]
        # a Python app is not a wasm one: its own wasm numbers answer none
        a = FmrbApp.wasm_app_stats(FmrbApp.pid())
        if a:
            v[0] = str(a["pages"]) + " pages, max " + str(a["max_pages"])
            v[1] = str(a["binary_size"]) + " B"
            v[2] = str(a["calls"]) + " calls"
            v[3] = str(a["hook_us"]) + " us, max " + str(a["hook_max_us"])
        w = FmrbApp.wasm_stats()
        if w:
            v[4] = str(w["apps"]) + ", pool " + str(w["pool_used"] // 1024) + " KB"
        gs = FmrbApp.gfx_stats()
        if gs:
            v[5] = str(gs["presents"])
        for i in range(6):
            self.row(6, 70, y(i + 3), labels[i], v[i])
        mask = FmrbUart.unit_mask()
        units = [str(u) for u in range(10) if mask & (1 << u)]
        self.row(6, 70, y(9), "uart units", " ".join(units) if units else "none")
        self.row(6, 70, y(10), "UART2", self.uart)
        if self.uart == "refused":
            self.text(6, y(11), self.uart_refuse, INK_SUB)

    # Opens UART2 on pins 47 (TX) and 48 (RX), sends a line and reads it back
    # (the sim's UART is a loopback), then closes it; when it does not open,
    # the reason is kept to be shown.
    def try_uart(self):
        r = FmrbUart.open(2, 47, 48, 115200, 8, 1, 0, 4096)
        if r != 0:
            self.uart = "refused"
            self.uart_refuse = uart_refusal(r)
        else:
            FmrbUart.write(2, "tour\n")
            line = FmrbUart.read_line(2)
            self.uart = "echo tour" if line == b"tour\n" else "sent, no echo"
            FmrbUart.close(2)
        Log.info("tour: UART2 " + self.uart)

    # ---- the page frame

    def draw(self):
        g = self.gfx
        w = g.area_width
        h = g.area_height
        g.fill_rect(0, 0, w, h, PAPER)
        self.text(4, 2, str(self.page + 1) + "/10 " + PAGES[self.page], INK)
        p = self.page
        if p == P_SHAPES:
            self.draw_shapes()
        elif p == P_TEXT:
            self.draw_text_page()
        elif p == P_IMAGE:
            self.draw_image()
        elif p == P_SPRITES:
            self.draw_sprites()
        elif p == P_TILES:
            self.draw_tiles()
        elif p == P_SOUND:
            self.draw_sound()
        elif p == P_FILES:
            self.draw_files()
        elif p == P_INPUT:
            self.draw_input()
        elif p == P_SYSTEM:
            self.draw_system()
        else:
            self.draw_system_plus()
        self.text(4, h - 10, KEYS[self.page], INK_SUB)
        g.present()

    # Leaves the page shown, then enters p.
    def set_page(self, p):
        if self.page == P_SPRITES:
            self.show_sprites(False)
        elif self.page == P_SOUND:
            self.stop_tune()
        elif self.page == P_FILES:
            self.clean_files()
        self.page = p
        Log.info("tour: page " + PAGES[p])
        if p == P_SPRITES:
            self.show_sprites(True)
        elif p == P_FILES:
            self.setup_files()
            self.file_last = 0
        self.draw()

    # ---- the hooks

    def on_destroy(self):
        self.audio.note_off(0)
        self.audio.note_off(1)
        self.audio.stop()
        self.clean_files()
        if self.img:
            self.gfx.delete_image(self.img["id"])
        self.gfx.delete_all_sprites()
        Log.info("tour: bye")

    def on_update(self):
        now = FmrbApp.uptime_ms()
        self.tick_sound(now)
        b = (now - self.started) // 500 % 2 == 0
        if b != self.blink:
            self.blink = b
            if self.page == P_SYSTEM:
                self.draw()
        if self.page == P_SPRITES:
            self.step_sprites()
        if now // 1000 != self.second:
            self.second = now // 1000
            if self.page == P_SYSTEM_PLUS:
                self.draw()
        return 100

    def key(self, ev):
        sc = ev["scancode"]
        ch = ev["character"]
        if ch == 0x71:                                  # q
            self.stop()
            return
        if sc == 0x4F:                                  # right
            self.set_page((self.page + 1) % N_PAGES)
            return
        if sc == 0x50:                                  # left
            self.set_page((self.page + N_PAGES - 1) % N_PAGES)
            return
        if 0x1E <= sc <= 0x26:                          # 1-9
            self.set_page(sc - 0x1E)
            return
        if sc == 0x27:                                  # 0
            self.set_page(9)
            return
        p = self.page
        if p == P_TEXT:
            if sc == 0x17:                              # T
                self.font_mode = (self.font_mode + 1) % 3
        elif p == P_IMAGE:
            if sc == 0x0C:                              # I
                self.img_shown = not self.img_shown
        elif p == P_SPRITES:
            if sc == 0x0B and self.spr_ok:              # H
                self.hidden0 = not self.hidden0
                self.gfx.set_sprite_visible(self.sprites[0], not self.hidden0)
            elif sc == 0x13:                            # P
                self.paused = not self.paused
        elif p == P_SOUND:
            if sc == 0x16:                              # S
                self.scale_i = 0
                self.scale_at = FmrbApp.uptime_ms()
            elif sc == 0x05:                            # B
                self.note(1, 988, 90, 14)
            elif sc == 0x10:                            # M
                self.toggle_tune()
            elif sc == 0x19:                            # V
                self.play_voice()
            elif sc == 0x1B:                            # X
                self.silence()
                self.stop_tune()
        elif p == P_FILES:
            self.file_key(sc)
        elif p == P_INPUT:
            if sc == 0x2A:                              # backspace
                self.typed = ""
                self.pts = []
            elif 0x20 <= ch < 0x7F:
                self.typed = (self.typed + chr(ch))[-30:]   # keep the last 30
        elif p == P_SYSTEM_PLUS:
            if sc == 0x06:                              # C
                FmrbApp.set_clipboard("copied by the tour")
            elif sc == 0x18:                            # U
                self.try_uart()
        self.draw()

    def on_event(self, ev):
        if not self.running:                            # the close button
            return
        kind = ev.get("type")
        if kind == "mouse_down":
            if (ev["button"] == 1 and self.page == P_INPUT and
                    6 < ev["x"] < 221 and Y0 + 16 < ev["y"] < Y0 + 99):
                self.pen = True
                self.add_point(ev["x"], ev["y"], True)
        elif kind == "mouse_move":
            if self.pen:
                self.add_point(ev["x"], ev["y"], False)
        elif kind == "mouse_up":
            if ev["button"] != 1:
                return
            self.input = "click " + str(ev["x"]) + "," + str(ev["y"])
            if self.pen:
                self.pen = False
                self.draw()
                return
            self.set_page((self.page + 1) % N_PAGES)
        elif kind == "key_down":
            ch = ev["character"]
            if 0x20 < ch < 0x7F:
                self.input = "key " + chr(ch)
            else:
                self.input = "key code " + str(ev["keycode"])
            self.key(ev)


# v moved by d and kept in lo..hi, d turned at an end: the new v and d.
def bounce(v, d, lo, hi):
    v += d
    if v < lo:
        return lo, -d
    if v > hi:
        return hi, -d
    return v, d


def clamp(v, lo, hi):
    return lo if v < lo else hi if v > hi else v


TourApp().start()
