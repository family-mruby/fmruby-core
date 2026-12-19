# SystemDesktopApp's background layer (@bg_gfx): which wallpaper is drawn,
# getting it where the graphics side can read it, and the memory stats.
#
# Part of the class itself, not a mixin (system_desktop.app.rb says why). It
# is loaded first, so a constant defined here may not use the class's others.

class SystemDesktopApp < FmrbApp
  # Wallpaper. The theme decides which of the shipped pictures is used, and a
  # path in system_conf.toml's `wallpaper` beats that -- one line, so a
  # machine can wear anything the user drops in /home.
  #
  # Modern reads the file itself; on Retro and the simulation the graphics
  # side has its own filesystem and reads one fixed name out of it, so the
  # chosen picture is transferred over that name first (which is what the
  # boot-time [[sync_files]] entry used to be for on its own).
  BG_DIR = "/usr/share/backgrounds/"
  # The sizes the shipped pictures come in, smallest first (wallpaper_cover).
  BG_SIZES = [[426, 240], [640, 360], [852, 480], [1280, 720]]
  BG_LOCAL = (FmrbConst::PLATFORM == "esp32" && FmrbConst::CHIP_MODEL == "ESP32-P4")
  BG_SHARED_NAME = "bg_426x240.png"
  # GRAPHICS-SIDE path, not a local file: create_image sends it verbatim to
  # the graphics processor, which resolves it on its own filesystem (with a
  # /flash prefix on the device side).
  # - Modern (ESP32-P4): the graphics side shares this chip's storage, so it
  #   reads the shipped asset directly. No sync entry exists on P4 -- the
  #   old /data path silently blanked when the asset moved out of /data.
  # - Retro / Linux sim: the graphics side is a separate processor/process;
  #   the kernel file-sync (system_conf.toml, Linux) pushes the asset to its
  #   /flash/data, which that side sees as /data.
  BG_IMAGE_PATH = BG_LOCAL ? "#{BG_DIR}#{BG_SHARED_NAME}" : "/data/#{BG_SHARED_NAME}"

  # ---- Background layer (@bg_gfx) ----

  def draw_background
    return unless @bg_gfx
    @bg_gfx.clear(BG_COLOR)
    path = wallpaper_path
    img = path ? @bg_gfx.create_image(path) : nil
    if img
      @bg_gfx.draw_image(img[:id], x: @wallpaper_x, y: @wallpaper_y)
      @bg_gfx.delete_image(img[:id])
    end
    draw_desktop_icons
    @bg_gfx.present
  end

  # ---- Which picture, and getting it where the graphics side can see it ----

  # The file to draw, or nil for none (a plain BG_COLOR desktop). Worked out
  # once and remembered: draw_background also runs on every resize, and the
  # transfer below must not run with it.
  def wallpaper_path
    return @wallpaper_path if @wallpaper_resolved
    @wallpaper_resolved = true
    @wallpaper_x = 0
    @wallpaper_y = 0
    @wallpaper_path = resolve_wallpaper
    # Not the assignment on its own: Spinel compiles a trailing `@x = f` as a
    # statement and returns nil, so the first call handed back nothing and the
    # desktop came up without a wallpaper. Only under Spinel, and only on the
    # first call -- the memoised second one was right, which is what made it
    # look like the file had failed to load.
    @wallpaper_path
  end

  def resolve_wallpaper
    chosen = wallpaper_setting
    return nil if chosen == "none"
    src = (chosen && chosen.length > 0) ? chosen : theme_wallpaper
    return nil unless src
    return src if BG_LOCAL
    # The graphics side reads its own /data by one fixed name. sync_file
    # compares size and CRC32, so the usual case (nothing changed) costs a
    # comparison and no transfer.
    @bg_gfx.sync_file(src, dest: "/flash/data/#{BG_SHARED_NAME}")
    BG_IMAGE_PATH
  end

  # The shipped picture that goes with the theme in force: the neon one for
  # cyberpunk, the western one otherwise. One file per size, so the name
  # carries the screen; a size we ship nothing for falls back to the smallest.
  #
  # Every step is checked, including the last one. It used to return the
  # 426x240 name unchecked, on the reasoning that it "is what every machine
  # has" -- which is not true of a machine whose storage is older than the
  # picture. A Tab5 flashed before bg_cyber_426x240.png was added (2026-09-02)
  # showed no wallpaper at all when the theme was set to cyberpunk, and the
  # only trace was one line from the graphics side:
  #   E display_local: CREATE_IMAGE_FROM_FILE: cannot open .../bg_cyber_426x240.png
  # The desktop never learns that, so it has to look before it points.
  # bg_426x240.png is the true last resort: it has shipped since the first
  # build that had a wallpaper at all.
  def theme_wallpaper
    stem = cfg_current_preset == "cyberpunk" ? "bg_cyber_" : "bg_"
    # File.exist? asks this side, which is the one holding the source.
    # gfx.file_status would ask the graphics side about a file it never has.
    sized = "#{BG_DIR}#{stem}#{@window_width}x#{@window_height}.png"
    return sized if File.exist?(sized)
    if @window_width > BG_SIZES[0][0] || @window_height > BG_SIZES[0][1]
      cover = wallpaper_cover(stem)
      return cover if cover
    end
    smallest = "#{BG_DIR}#{stem}426x240.png"
    return smallest if File.exist?(smallest)
    fallback = "#{BG_DIR}bg_426x240.png"
    Log.warn("wallpaper: #{smallest} is missing, using #{fallback}")
    fallback
  end

  # A screen larger than every device's with no picture of its own size (the
  # native compositor's, doc/linux_native L9d: 640x400 on a 1280x800 output):
  # the smallest shipped picture that covers it, centred (cropped evenly),
  # else the largest, centred on the desktop's colour. nil when there is none.
  def wallpaper_cover(stem)
    found = nil
    i = 0
    while i < BG_SIZES.size
      w = BG_SIZES[i][0]
      h = BG_SIZES[i][1]
      path = "#{BG_DIR}#{stem}#{w}x#{h}.png"
      if File.exist?(path)
        found = path
        @wallpaper_x = (@window_width - w) / 2
        @wallpaper_y = (@window_height - h) / 2
        return found if w >= @window_width && h >= @window_height
      end
      i += 1
    end
    found
  end

  # The `wallpaper` line of system_conf.toml, or nil when it is not set. Read
  # here rather than through FmrbApp.config, which answers with sections; this
  # is one top-level key and the file is small.
  def wallpaper_setting
    begin
      f = File.open("/etc/system_conf.toml", "r")
      text = f.read
      f.close
    rescue => e
      Log.warn("wallpaper: cannot read system_conf.toml: #{e.message}")
      return nil
    end
    return nil if text.nil?
    value = nil
    text.split("\n").each do |raw|
      line = raw.strip
      break if line.start_with?("[")      # top-level keys only
      next unless line.start_with?("wallpaper")
      idx = line.index("=")
      next unless idx
      v = line[idx + 1, line.length - idx - 1].to_s.strip
      hash_idx = v.index("#")
      v = v[0, hash_idx].to_s.strip if hash_idx
      if v.length >= 2 && v.start_with?("\"") && v.end_with?("\"")
        v = v[1, v.length - 2].to_s
      end
      value = v
    end
    value
  end

  def draw_memory_stats
    return unless @bg_gfx
    if @counter % @mem_update_interval == 0
      begin
        processes = FmrbApp.ps
        heap_info = FmrbApp.heap_info
        sys_pool_info = FmrbApp.sys_pool_info
        return if processes.nil?

        stats_area_width = 150
        y_offset = @window_height - 50
        x_offset = 2
        line_height = 8

        @bg_gfx.fill_rect(x_offset, @window_height/2, x_offset + stats_area_width, y_offset + line_height, BG_COLOR)

        if heap_info && heap_info[:total] > 0
          heap_used_kb = (heap_info[:total] - heap_info[:free]) / 1024
          heap_total_kb = heap_info[:total] / 1024
          text = "Heap: #{heap_used_kb}KB/#{heap_total_kb}KB"
          @bg_gfx.draw_text(x_offset, y_offset, text, FmrbGfx::BLUE)
          y_offset -= line_height
        end

        if sys_pool_info && sys_pool_info[:total] > 0
          sys_used_kb = sys_pool_info[:used] / 1024
          sys_total_kb = sys_pool_info[:total] / 1024
          text = "SysPool: #{sys_used_kb}KB/#{sys_total_kb}KB"
          @bg_gfx.draw_text(x_offset, y_offset, text, FmrbGfx::BLUE)
          y_offset -= line_height
        end

        # One pass, no intermediate array: select + each would be two blocks
        # (~0.4 ms each) and a throwaway Array every time this redraws.
        pi = 0
        while pi < processes.size
          p = processes[pi]
          pi += 1
          next unless p[:state] == FmrbConst::PROC_STATE_RUNNING ||
                      p[:state] == FmrbConst::PROC_STATE_SUSPENDED
          mem_used_kb = p[:mem_used] / 1024
          mem_total_kb = p[:mem_total] / 1024
          text = "#{p[:name]}: #{mem_used_kb}KB/#{mem_total_kb}KB"
          @bg_gfx.draw_text(x_offset, y_offset, text, FmrbGfx::BLUE)
          y_offset -= line_height
        end

        @bg_gfx.present
      rescue => e
        Log.error("Error getting memory stats: #{e.message}")
      end
    end
  end
end
