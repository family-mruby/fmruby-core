# SystemDesktopApp's boot screen: the CRT power-on reveal over the logo and
# its chime, then the desktop or the startup app (system_conf's startup_app).
#
# Part of the class itself, not a mixin (system_desktop.app.rb says why). It
# is loaded first, so a constant defined here may not use the class's others.

class SystemDesktopApp < FmrbApp
  BOOT_IMAGE_PATH = "/boot/boot.png"
  # CRT power-on reveal (doc/boot_splash). The foreground canvas starts black
  # over the logo layer; a thin white line appears in the middle, stretches to
  # the full width, then opens up and down (punched to the color key 0x01) to
  # show the logo screen, which stays until the desktop takes over. (There was
  # a white "brightness peak" on the logo once it was open; it read as a
  # flicker and went, 2026-12-12.)
  #
  # Every stage is placed on the wall clock (ms since the first tick), not on
  # a count of frames: a slow frame must not stretch the show or pull it
  # apart from the sound (the chime starts on the first tick). Each frame
  # only draws the strips that changed.
  BOOT_FRAME_MS = 33
  BOOT_LINE_H = 2           # the line's height in pixels
  BOOT_STRETCH_START_MS = 90   # the short line holds until here...
  BOOT_OPEN_START_MS = 260     # ...and spans the full width here
  BOOT_OPEN_END_MS = 500       # fully open: the chord starts
  BOOT_END_MS = 1200           # the desktop takes over

  # The boot chime: two FMSQ sequences, one per APU instance, made by
  # tools/boot_chime.rb and timed to the stages above in 60 Hz frames. Loaded
  # inline (each file is under the 176-byte message) and started together on
  # the first tick. The slots are the audio side's machine-wide table, so
  # they sit well away from the small numbers the apps use (0, 4, 12-14).
  BOOT_CHIME_MAIN_PATH = "/boot/boot_chime_main.fmsq"
  BOOT_CHIME_SUB_PATH = "/boot/boot_chime_sub.fmsq"
  BOOT_CHIME_SLOT_MAIN = 200
  BOOT_CHIME_SLOT_SUB = 201

  # ---- Boot animation ----

  def start_boot_animation
    return unless @gfx && @bg_gfx

    # `boot_splash = false` in system_conf skips the logo and the jingle. The
    # machine that exists to run one thing does not want the ceremony every
    # time (BOOT_END_MS). Only the show is skipped: :skip sends the next
    # on_update straight to finish_boot_animation, which is where the cursor,
    # boot_complete!, the compositing switch and the startup app all live.
    if read_conf_string("boot_splash") == "false"
      @boot_anim_state = :skip
      return
    end

    # Cover both canvases: white background, black foreground overlay.
    @bg_gfx.clear(0xFF)
    @bg_gfx.present
    @gfx.clear(0x00)
    @gfx.present

    # Load logo onto background layer, centered (hidden under black @gfx).
    @boot_img = @bg_gfx.create_image(BOOT_IMAGE_PATH)
    if @boot_img
      cx = (@window_width  - @boot_img[:width])  / 2
      cy = (@window_height - @boot_img[:height]) / 2
      @bg_gfx.draw_image(@boot_img[:id], x: cx, y: cy)
      @bg_gfx.present
    else
      Log.warn("Boot logo not found: #{BOOT_IMAGE_PATH}")
    end

    # The clock starts at the first tick, not here: what is left of
    # on_create and the first wait would otherwise eat the first stage.
    @boot_t0 = 0
    @boot_lx0 = 0
    @boot_lx1 = 0
    @boot_open_h = 0
    @boot_anim_state = :revealing

    @boot_audio = FmrbAudio.new(self)
    @boot_chime = load_boot_chime ? 1 : 0
  end

  # Send the two chime sequences to the audio side. False (and silence) when
  # either file is missing.
  def load_boot_chime
    main = read_boot_chime(BOOT_CHIME_MAIN_PATH)
    sub = read_boot_chime(BOOT_CHIME_SUB_PATH)
    return false unless main && sub
    @boot_audio.load_fmsq(BOOT_CHIME_SLOT_MAIN, main)
    @boot_audio.load_fmsq(BOOT_CHIME_SLOT_SUB, sub)
    true
  end

  def read_boot_chime(path)
    data = nil
    begin
      f = File.open(path, "r")
      data = f.read
      f.close
    rescue => e
      Log.warn("Boot chime not found: #{path}")
      return nil
    end
    data
  end

  # Ease-out on integers: how far along `span` we are after `t` of `dur`
  # (fast at first, slowing to a stop; no Float).
  def boot_ease_out(span, t, dur)
    return span if t >= dur
    return 0 if t <= 0
    r = dur - t
    span - span * r * r / (dur * dur)
  end

  def tick_boot_animation
    case @boot_anim_state
    when :revealing
      now = Machine.board_millis
      if @boot_t0 == 0
        @boot_t0 = now
        start_boot_chime
      end
      el = now - @boot_t0
      if el >= BOOT_END_MS
        finish_boot_animation
        return
      end
      @gfx.present if draw_boot_frame(el)
    when :skip
      finish_boot_animation
    end
  end

  # Draw what changed since the last frame for the moment `el` (ms). True
  # when something was drawn (and the canvas needs a present).
  def draw_boot_frame(el)
    w = @window_width
    h = @window_height
    cx = w / 2
    ly = h / 2 - BOOT_LINE_H / 2
    drew = false

    # 1-2. The line: a short dash, then stretching to the full width.
    if el < BOOT_OPEN_START_MS
      half0 = w / 16
      half = half0 + boot_ease_out(cx - half0, el - BOOT_STRETCH_START_MS,
                                   BOOT_OPEN_START_MS - BOOT_STRETCH_START_MS)
      x0 = cx - half
      x1 = cx + half
      x1 = w if x1 > w
      if @boot_lx1 == 0
        @gfx.fill_rect(x0, ly, x1 - x0, BOOT_LINE_H, 0xFF)
        drew = true
      elsif x0 < @boot_lx0
        # Only the two new ends.
        @gfx.fill_rect(x0, ly, @boot_lx0 - x0, BOOT_LINE_H, 0xFF)
        @gfx.fill_rect(@boot_lx1, ly, x1 - @boot_lx1, BOOT_LINE_H, 0xFF)
        drew = true
      end
      @boot_lx0 = x0
      @boot_lx1 = x1
      return drew
    end

    # 3. Opening up and down. 0x01 is the foreground canvas' color key, so a
    # punched strip shows the logo layer under it. Only the strips the band
    # grew by since the last frame are punched.
    full = h - h / 2   # rows below the middle (>= the rows above it)
    if @boot_open_h < full
      oh = BOOT_LINE_H / 2 + boot_ease_out(full - BOOT_LINE_H / 2,
                                           el - BOOT_OPEN_START_MS,
                                           BOOT_OPEN_END_MS - BOOT_OPEN_START_MS)
      if oh > @boot_open_h
        prev = @boot_open_h
        # Above the middle: rows [h/2 - oh, h/2 - prev), clipped at row 0.
        t0 = h / 2 - oh
        t0 = 0 if t0 < 0
        t1 = h / 2 - prev
        @gfx.fill_rect(0, t0, w, t1 - t0, 0x01) if t1 > t0
        # Below it: rows [h/2 + prev, h/2 + oh).
        @gfx.fill_rect(0, h / 2 + prev, w, oh - prev, 0x01)
        @boot_open_h = oh
        drew = true
      end
    end
    drew
  end

  # Both instances on the same frame as the line: MAIN then SUB, back to
  # back, so the two players start on the same audio frame (the doubled G2
  # bass only adds up when its two triangles are in phase).
  def start_boot_chime
    return unless @boot_chime == 1
    @boot_audio.play_slot(BOOT_CHIME_SLOT_MAIN, instance: FmrbAudio::MAIN)
    @boot_audio.play_slot(BOOT_CHIME_SLOT_SUB, instance: FmrbAudio::SUB)
    @boot_chime = 2
  end

  def finish_boot_animation
    if @boot_img
      @bg_gfx.delete_image(@boot_img[:id])
      @boot_img = nil
    end
    # The chime has ended by now (silent at 1190 ms) unless the show was cut
    # short; stop stops both players either way. It also takes the desktop
    # off the kernel's list of apps playing music, where play_slot put it:
    # left there, the desktop -- which never exits -- would count as still
    # playing and the kernel would never stop a song a crashed app left on.
    if @boot_audio && @boot_chime == 2
      @boot_audio.stop
    end
    @boot_chime = 0
    @boot_audio = nil

    # A fullscreen startup app is about to take the screen, and it needs
    # seconds to get there (about 5 on a Tab5 for the App Store, measured
    # from its spawn to its first output). Painting the desktop first means
    # the wallpaper and the taskbar sit there for those seconds and are then
    # covered -- so when we know what is coming, do not paint at all. Instead
    # say what is being waited for, in the middle of the screen.
    #
    # Only the picture is skipped. The desktop is fully alive underneath, and
    # the way back is already built: enter_fullscreen suspends it and the
    # resume path redraws both layers, so closing the app gives a correct
    # desktop with nothing extra here.
    @direct_boot = false
    startup = read_conf_string("startup_app")
    info = (startup && !startup.empty?) ? startup_app_info(startup) : nil
    if info && info[:fullscreen]
      @direct_boot = true
      @starting_name = info[:label]
      @starting_at = Machine.board_millis
      @direct_boot_until = @starting_at + STARTING_TIMEOUT_MS
      draw_direct_boot
    else
      draw_background
      draw_foreground
    end
    FmrbApp.enable_cursor
    @boot_anim_state = :done

    # Status LED switches from boot fast-blink to heartbeat once the desktop
    # is fully interactive. After this point, a missing heartbeat is the
    # primary signal of a real system hang (WDT IDLE monitoring is off).
    FmrbKernel.boot_complete!

    # From here on the desktop main canvas only ever has the menu bar +
    # whatever overlays are open. Switch to region-based compositing so
    # the graphics-audio side stops walking the ~71k transparent pixels
    # in the rest of the canvas every frame.
    #
    # Not while direct boot is waiting: the regions describe a desktop, and
    # there is no menu bar on the canvas yet. Full-area compositing for those
    # few seconds is what this machine did before the optimisation existed;
    # the switch is thrown when the desktop is finally painted (clear_starting
    # or on_resume).
    unless @direct_boot
      @composite_regions_enabled = true
      update_composite_regions
    end

    spawn_startup_app(startup)
  end

  # Name and window mode of the startup app, from its metadata as the kernel
  # reads it when it spawns it (FmrbApp.app_meta: the .app.toml and the
  # "#---fmrb" comment merged), so the two cannot disagree (a second config
  # key saying "this one is fullscreen" could). nil when the app has neither,
  # which lands on the ordinary path.
  def startup_app_info(script_path)
    meta = FmrbApp.app_meta(script_path)
    return nil unless meta
    label = meta["app_screen_name_#{FmrbI18n.lang}"] || meta["app_screen_name"] || ""
    { label: label, fullscreen: meta["default_window_mode"] == "fullscreen" }
  rescue => e
    Log.warn("startup_app_info: #{e.message}")
    nil
  end

  # The screen while a fullscreen startup app loads: no wallpaper, no menu
  # bar, just what is being waited for. Never a bare black screen -- someone
  # looking at it has to be able to tell waiting from hung.
  def draw_direct_boot
    @bg_gfx.clear(BG_COLOR)
    @bg_gfx.present
    @gfx.clear(0x01)
    draw_starting
    @gfx.present
  end

  # One app opened as soon as the desktop is up, named by `startup_app` in
  # system_conf. A machine that exists to run one thing boots into it, and the
  # browser turns ?app= in its URL into this key
  # (wasm/backend/page_settings_wasm.c).
  #
  # The file is read here rather than through FmrbApp.config, which returns
  # the tables of a section ([[launcher_exclude]] and the like) and has no way
  # to hand back one top-level string.
  def spawn_startup_app(name = nil)
    name = read_conf_string("startup_app") if name.nil?
    return if name.nil? || name.empty?
    Log.info("startup_app: #{name}")
    spawn_app(name)
  rescue => e
    Log.error("startup_app failed: #{e.message}")
  end
end
