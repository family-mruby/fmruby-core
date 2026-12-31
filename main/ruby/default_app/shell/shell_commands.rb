# Shell commands mixin - filesystem, run, process management, tab completion

module ShellCommandsMixin
  # Full words, matching the service rows the same `ps` prints under the host
  # (running / stopped / failed). The abbreviations read as a different
  # vocabulary in the same listing.
  STATE_NAMES = ["free", "init", "running", "suspended", "stopping"]
  TYPE_NAMES = ["kernel", "system", "user"]
  # FmrbApp.ps :vm_type (fmrb_vm_type_t): the engine an app runs on. "native"
  # is a Spinel program (the kernel, the desktop and the built-in apps).
  ENGINE_NAMES = ["mruby", "lua", "basic", "native", "python", "wasm"]
  # Index into TYPE_NAMES. Only user tasks can be ended with "kill".
  PROC_TYPE_USER = 2
  CP_CHUNK_SIZE = 4096  # cp/mv copy chunk size in bytes

  # anodes: how long a connect may take (a TLS handshake is 10-20 s on a
  # board), the time the others' liveliness is given to come in after it,
  # how long each machine is waited for when asked (its profile, a status),
  # and how long the connection stays after the last anodes.
  ANODES_CONNECT_MS = 30000
  ANODES_SETTLE_MS = 1500
  ANODES_ASK_MS = 1000
  ANODES_KEEP_MS = 60000

  # Talking to the service host (doc/user_extension/services/plan.md).
  # Services live inside one app and have no pid of their own, so they are
  # addressed by name over Pub/Sub: requests go to one well-known topic and
  # the answers come back on a topic named after this shell's pid.
  SVC_CTL_TOPIC = "svc/ctl"
  # The host's app name in the task list. Used to tell "no services on this
  # machine" (say nothing) from "the host is not answering" (say so).
  SVC_HOST_NAME = "Services"
  # How long to wait for an answer before giving up, in milliseconds of wall
  # clock (on_update calls are not a clock: the shell's own frame time moves).
  # A list, a stop or a start is answered within a frame.
  SVC_REPLY_TIMEOUT_MS = 1000
  # An enable may have to load the service first, and loading means running
  # the compiler over its file: on a Tab5 that is around a second, and the
  # shorter budget reported "services host not running" and then, a moment
  # later, the answer.
  SVC_ENABLE_TIMEOUT_MS = 5000

  # +open_path+ asks the kernel to hand that file to the new app as soon as it
  # exists (as a file_selected control message). Needed for a fullscreen app:
  # spawning it suspends this shell, so a deferred relay from here never runs.
  def spawn_app(app_name, open_path = nil)
    app_name = "/app/tool/mruby.app.rb" if app_name == "mruby.app"
    app_name = "/app/tool/lua.app.lua" if app_name == "lua.app"
    app_name = "/app/tool/basic.app.bas" if app_name == "basic.app"
    Log.info("Requesting spawn: #{app_name}")

    data = {
      "cmd" => "spawn",
      "app_name" => app_name
    }
    data["open_path"] = open_path if open_path
    success = send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL, data)
    if success
      @history << "Spawned: #{app_name}"
      Log.info("Spawn request sent successfully")
    else
      @history << "Error: Failed to spawn #{app_name}"
      Log.error("Failed to send spawn request")
    end
  end

  def parse_command(line)
    # Strip whitespace and split by space
    parts = line.strip.split(' ')
    return nil, [] if parts.empty?

    cmd = parts[0]
    args = parts[1..-1] || []
    return cmd, args
  end

  def execute_command(cmd, args)
    case cmd
    when "cd"
      cmd_cd(args)
    when "pwd"
      cmd_pwd
    when "ls"
      cmd_ls(args)
    when "cat"
      cmd_cat(args)
    when "less"
      cmd_less(args)
    when "mkdir"
      cmd_mkdir(args)
    when "rm"
      cmd_rm(args)
    when "cp"
      cmd_cp(args)
    when "mv"
      cmd_mv(args)
    when "irb"
      cmd_irb
    when "run"
      cmd_run(args)
    when "open"
      cmd_open(args)
    when "ps"
      cmd_ps
    when "kill"
      cmd_kill(args)
    when "kill_job"
      cmd_kill_job(args)
    when "checkpoint"
      cmd_checkpoint(args)
    when "restore"
      cmd_restore(args)
    when "amove"
      cmd_move(args)
    when "anodes"
      cmd_anodes(args)
    when "asend"
      cmd_send(args)
    when "areceive"
      cmd_areceive(args)
    when "svc"
      cmd_svc(args)
    when "edit"
      cmd_edit(args)
    when "create_app"
      cmd_create_app(args)
    when "color"
      cmd_color(args)
    when "logo"
      show_logo
    when "gem"
      cmd_gem(args)
    when "help"
      @history << "Available commands:"
      @history << "  cd [path] - Change directory"
      @history << "  pwd - Print working directory"
      @history << "  ls [path] - List directory contents"
      @history << "  cat <file> - Display file contents"
      @history << "  less <file> - View file with paging (q to quit)"
      @history << "  mkdir <dir> - Create directory"
      @history << "  rm <path...> - Remove files (or empty directories)"
      @history << "  cp <src> <dst> - Copy file"
      @history << "  mv <src> <dst> - Move/rename file"
      @history << "  edit [-f] <file> - Open file in the editor (-f: fullscreen)"
      @history << "  create_app <name> - Generate the app /app/usr/<name>/ from template"
      @history << "  irb - Interactive Ruby ($shell = this shell app)"
      @history << "  open <file> - Open a file with the app it is associated with"
      @history << "  run <script> [&] - Run script"
      @history << "  run <script> > <file> - Redirect output"
      @history << "  ps - List tasks and jobs"
      @history << "  kill <pid|service> - End a user task (PID from ps), or stop a service by name"
      @history << "  kill_job <id> - Stop a background job (JOB id from ps)"
      @history << "  checkpoint [-r] <pid> - Write an app to an image and close it (-r: start it again)"
      @history << "  restore <image> - Start an app from its image (.ckpt)"
      @history << "  amove <pid|name> <node> - Move an app to another machine (its Asterism node ID; name as ps shows it)"
      @history << "  asend <node> <file> [-o] [-s] - Send a file over Asterism to another machine's /home/inbox (-o: overwrite; -s: its SD card's /sd/inbox)"
      @history << "  asend -a <node> <app> [-o] - Install an app (its folder or program) on another machine (-o: replace the one there)"
      @history << "  asend -c - Stop the file being sent"
      @history << "  asend -l - Who may send files here (by hand, and from the console)"
      @history << "  asend on|off - Keep the machines to send to (the window menu's Send to), or stop; asend: whether it is on"
      @history << "  anodes [list] - The machines on Asterism now (this one marked), with their names"
      @history << "  anodes info <node> - One machine: its profile, apps and their status, whether it takes files and apps"
      @history << "  areceive - Whether this machine receives files and apps, and from whom"
      @history << "  areceive on|off - Receive (and start the transfer app), or stop receiving"
      @history << "  areceive allow|deny <file|checkpoint|app> <node> - Who may send files / move apps / install apps here ('*': everyone on the network)"
      @history << "  areceive install ask|auto - Ask before an app sent here is installed (ask, the default), or not"
      @history << "  svc list - Background services (also shown by ps)"
      @history << "  svc start|stop <name> - Run/stop a service for this session"
      @history << "  svc enable|disable <name> - ...and remember it across boots"
      if FmrbGems.supported?
        @history << "  gem list - The Ruby gems installed here (sd: the SD card, internal: this machine's storage)"
        @history << "  gem search [word] - The gems of the App Store's lists"
        @history << "  gem install <name> [--to sd|internal] - Install a gem and what it needs (SD when a card is in)"
        @history << "  gem remove <name> [-f] [--from sd|internal] - Remove a gem (-f: even when an installed gem needs it)"
      end
      @history << "  color [bg|text <colour>] - The shell's own two colours"
      @history << "  logo - Draw the PicoRuby logo"
      @history << "  Ctrl+V - Paste the clipboard into the line"
      if FmrbApp.linux_available?
        @history << "  !<command> - Run a Linux command here (Ctrl+C stops it)"
        @history << "  ! - The Linux shell; exit (or Ctrl+D) comes back"
        @history << "  Ctrl+Shift+V - Paste into the Linux command running"
      end
      @history << "  help - Show this help message"
    else
      @history << "Unknown command: #{cmd}"
      @history << "Type 'help' for available commands"
    end
  end

  # The shell's own two colours.
  #
  # The system theme decides them until somebody says otherwise here; what
  # they say is kept in /home/colors.toml under [shell] and applies at once,
  # with no restart, because the shell holds its colours in variables rather
  # than in constants (the editor cannot, which is why its Colors dialog asks
  # for a reopen).
  def cmd_color(args)
    if args.empty?
      @history << "bg   #{FmrbColors.to_text(@bg_col)}"
      @history << "text #{FmrbColors.to_text(@ch_col)}"
      @history << "Usage: color bg|text <colour> | color names | color reset"
      @history << "A colour is a name (skyblue) or a number (0x1F)."
      return
    end
    sub = args[0]
    if sub == "names"
      line = ""
      i = 0
      while i < FmrbColors.palette_size
        n = FmrbColors.name_at(i)
        if line.length + n.length + 1 > 46
          @history << line
          line = ""
        end
        line = line.length == 0 ? n : line + " " + n
        i += 1
      end
      @history << line if line.length > 0
      return
    end
    if sub == "reset"
      FmrbColors.clear("shell")
      @bg_col = FmrbConst::THEME_WINDOW_BG
      @ch_col = FmrbConst::THEME_TEXT
      apply_colors
      @history << "colours back to the theme"
      return
    end
    if sub != "bg" && sub != "text"
      @history << "Usage: color bg|text <colour> | color names | color reset"
      return
    end
    if args.size < 2
      @history << "Usage: color #{sub} <colour>   (color names lists them)"
      return
    end
    value = FmrbColors.to_color(args[1])
    if value.nil?
      @history << "not a colour: #{args[1]} (try `color names`, or 0x00 to 0xFF)"
      return
    end
    if sub == "bg"
      @bg_col = value
    else
      @ch_col = value
    end
    unless FmrbColors.set("shell", sub, value)
      @history << "(could not write /home/colors.toml -- this session only)"
    end
    apply_colors
    @history << "#{sub} = #{FmrbColors.to_text(value)}"
  end

  # The widgets carry their own copy of the background, and the update loop
  # owns the repaint, so both have to be told.
  def apply_colors
    if @ui
      @ui.bg = @bg_col
      @ui.invalidate_all
    end
    @need_full_redraw = true
    nil
  end

  # Filesystem root - "/" is the user-facing root. The HAL resolver maps it
  # to LittleFS (ESP32) or to the local "flash" directory (Linux).
  def detect_fs_root
    "/"
  end

  def cmd_cd(args)
    Log.debug("cmd_cd called with args: #{args.inspect}")
    target_dir = if args.empty?
                   "/"  # cd without args goes to root
                 else
                   args[0]
                 end
    Log.debug("target_dir: #{target_dir}")

    # Resolve relative path
    new_dir = if target_dir.start_with?("/")
                target_dir  # Absolute path
              else
                # Relative path - append to current directory
                if @current_dir == "/"
                  "/" + target_dir
                else
                  @current_dir + "/" + target_dir
                end
              end
    Log.debug("new_dir (before normalize): #{new_dir}")

    # Normalize path: resolve "." / ".." segments and collapse "//" runs so
    # the result is a clean absolute path. Done in Ruby because some VFS
    # backings (e.g. LittleFS) do not understand ".." on opendir.
    resolved = []
    new_dir.split("/").each do |seg|
      next if seg.empty? || seg == "."
      if seg == ".."
        resolved.pop
      else
        resolved << seg
      end
    end
    new_dir = resolved.empty? ? "/" : "/" + resolved.join("/")
    Log.debug("new_dir (after normalize): #{new_dir}")

    # Existence check via opendir - the HAL recognises virtual mount-point
    # parents like "/mnt" so this works for them too.
    begin
      Log.debug("Trying to open directory: #{new_dir}")
      dir = Dir.open(new_dir)
      dir.close
      @current_dir = new_dir
      Log.info("Changed to directory: #{@current_dir}")
    rescue => e
      Log.error("Error: #{e.message}")
      @history << "cd: #{target_dir}: No such directory"
    end
  end

  def cmd_pwd
    @history << @current_dir
  end

  def cmd_ls(args)
    virtual_path = if args.empty?
                     @current_dir
                   elsif args[0].start_with?("/")
                     args[0]
                   else
                     if @current_dir == "/"
                       "/" + args[0]
                     else
                       @current_dir + "/" + args[0]
                     end
                   end

    begin
      dir = Dir.open(virtual_path)
      entries = []
      while (entry = dir.read)
        entries << entry
      end
      dir.close

      if entries.empty?
        @history << "(empty directory)"
      else
        entries.sort.each do |entry|
          entry_virtual = virtual_path == "/" ? "/#{entry}" : "#{virtual_path}/#{entry}"
          is_dir = false
          begin
            d = Dir.open(entry_virtual)
            d.close
            is_dir = true
          rescue
          end
          label = is_dir ? "#{entry}/" : entry
          @history << "  #{label}"
        end
      end
    rescue => e
      @history << "Error: #{e.message}"
    end
  end

  def cmd_cat(args)
    if args.empty?
      @history << "Error: cat requires a file path"
      return
    end

    path = args.join(' ')

    # Resolve to virtual path first
    virtual_path = if path.start_with?("/")
                     path
                   else
                     if @current_dir == "/"
                       "/" + path
                     else
                       @current_dir + "/" + path
                     end
                   end

    # The file is read a piece at a time and each line goes into the
    # history as it is found, the history trimmed to its scrollback as it
    # grows. Reading it whole asked the pool for one block of the file's
    # size and then a string per line on top: a 452 KB file ran the pool out
    # and the NoMemoryError ended shell_task (doc/archive/launcher_curation/report/sh1.md).
    file = nil
    begin
      file = File.open(virtual_path, "r")
      max_display_width = (@user_area_width - 4) / @char_width
      max_bytes = (max_display_width + 1) * 4
      carry = ""
      blank = 0     # empty lines held back: split("\n") drops trailing ones
      shown = false
      while true
        chunk = file.read(CAT_CHUNK)
        break if chunk.nil? || chunk.bytesize == 0
        buf = carry.bytesize == 0 ? chunk : carry + chunk
        n = buf.bytesize
        pos = 0
        while (nl = buf.byteindex("\n", pos))
          if nl == pos
            blank += 1
          else
            cat_flush_blank(blank)
            blank = 0
            cat_line(buf.byteslice(pos, nl - pos), max_display_width)
            shown = true
          end
          pos = nl + 1
        end
        carry = pos < n ? buf.byteslice(pos, n - pos) : ""
        # A line longer than the screen is cut to its width anyway, so
        # past enough bytes for that (4 to a character) the rest is dropped
        # as it comes: a file with no newlines does not build up into one
        # string. What is left still reads longer than the width, so the
        # line gets its "..." as before.
        carry = carry.byteslice(0, max_bytes) if carry.bytesize > max_bytes
      end
      if carry.bytesize > 0
        cat_flush_blank(blank)
        cat_line(carry, max_display_width)
        shown = true
      end
      @history << "(empty file)" unless shown
    rescue => e
      @history << "Error: #{e.message}"
    ensure
      file.close if file && !file.closed?
    end
  end

  CAT_CHUNK = 4096

  def cat_flush_blank(count)
    while count > 0
      @history << ""
      count -= 1
    end
  end

  def cat_line(line, max_display_width)
    # Truncate long lines to avoid display issues
    if line.length > max_display_width
      @history << line[0...max_display_width] + "..."
    else
      @history << line
    end
    trim_history
  end

  # Resolve user-supplied path against @current_dir into a normalized virtual
  # path (always absolute, no trailing slash except for root, no "//").
  def resolve_virtual_path(path)
    v = if path.start_with?("/")
          path
        elsif @current_dir == "/"
          "/" + path
        else
          @current_dir + "/" + path
        end
    while v.include?("//")
      v = v.gsub("//", "/")
    end
    v = v[0...-1] if v.length > 1 && v.end_with?("/")
    v
  end

  def virtual_basename(virtual_path)
    return "" if virtual_path.nil? || virtual_path.empty?
    idx = virtual_path.rindex("/")
    idx ? virtual_path[(idx + 1)..-1] : virtual_path
  end

  def virtual_is_dir?(virtual_path)
    d = Dir.open(virtual_path)
    d.close
    true
  rescue
    false
  end

  def virtual_file_exists?(virtual_path)
    File.exist?(virtual_path)
  rescue
    false
  end

  def cmd_mkdir(args)
    if args.empty?
      @history << "Usage: mkdir <dir>"
      return
    end
    target = resolve_virtual_path(args[0])
    if virtual_is_dir?(target)
      @history << "mkdir: #{args[0]}: already exists"
      return
    end
    begin
      Dir.mkdir(target)
      Log.info("mkdir: #{target}")
    rescue => e
      @history << "mkdir: #{args[0]}: #{e.message}"
    end
  end

  def cmd_rm(args)
    if args.empty?
      @history << "Usage: rm <path...>"
      return
    end
    args.each do |arg|
      target = resolve_virtual_path(arg)
      if virtual_is_dir?(target)
        # Try to remove as empty directory
        begin
          Dir.delete(target)
          Log.info("rm: dir #{target}")
        rescue => e
          @history << "rm: #{arg}: #{e.message} (not empty?)"
        end
      elsif virtual_file_exists?(target)
        begin
          File.delete(target)
          Log.info("rm: file #{target}")
        rescue => e
          @history << "rm: #{arg}: #{e.message}"
        end
      else
        @history << "rm: #{arg}: No such file or directory"
      end
    end
  end

  # Copy a single file in CP_CHUNK_SIZE chunks. Returns true on success.
  def copy_file_chunked(src_virtual, dst_virtual)
    src = nil
    dst = nil
    begin
      src = File.open(src_virtual, "r")
      dst = File.open(dst_virtual, "w")
      while true
        chunk = src.read(CP_CHUNK_SIZE)
        break if chunk.nil? || chunk.length == 0
        dst.write(chunk)
      end
      true
    rescue => e
      @history << "Error: #{e.message}"
      false
    ensure
      src.close if src
      dst.close if dst
    end
  end

  # Resolve cp/mv destination: if dst is an existing directory,
  # append basename(src). Returns the final destination virtual path.
  def resolve_cp_dst(src_virtual, dst_arg)
    dst = resolve_virtual_path(dst_arg)
    if virtual_is_dir?(dst)
      base = virtual_basename(src_virtual)
      dst = dst == "/" ? "/" + base : dst + "/" + base
    end
    dst
  end

  def cmd_cp(args)
    if args.length < 2
      @history << "Usage: cp <src> <dst>"
      return
    end
    src = resolve_virtual_path(args[0])
    unless virtual_file_exists?(src)
      @history << "cp: #{args[0]}: No such file"
      return
    end
    if virtual_is_dir?(src)
      @history << "cp: #{args[0]}: is a directory (not supported)"
      return
    end
    dst = resolve_cp_dst(src, args[1])
    if src == dst
      @history << "cp: source and destination are the same"
      return
    end
    if copy_file_chunked(src, dst)
      Log.info("cp: #{src} -> #{dst}")
    end
  end

  def cmd_mv(args)
    if args.length < 2
      @history << "Usage: mv <src> <dst>"
      return
    end
    src = resolve_virtual_path(args[0])
    unless virtual_file_exists?(src)
      @history << "mv: #{args[0]}: No such file"
      return
    end
    if virtual_is_dir?(src)
      @history << "mv: #{args[0]}: is a directory (not supported)"
      return
    end
    dst = resolve_cp_dst(src, args[1])
    if src == dst
      @history << "mv: source and destination are the same"
      return
    end
    begin
      File.rename(src, dst)
      Log.info("mv: #{src} -> #{dst}")
    rescue => e
      @history << "mv: #{e.message}"
    end
  end

  # less reads the file in place (doc/archive/launcher_curation/report/sh2.md). The
  # rows it shows are the file's lines cut to max_chars characters (an empty
  # line is one empty row, a line that fills its last row exactly has no
  # empty row after it), as when the whole file was read into an Array of
  # rows; but only the byte offset of every LESS_STEP-th row is kept, and a
  # page is read from the nearest one with seek. A 452 KB help file was
  # about 12,000 rows held as strings, which ran the shell's pool out.
  LESS_STEP = 32

  def cmd_less(args)
    if args.empty?
      @history << "Usage: less <file>"
      return
    end
    target = resolve_virtual_path(args[0])
    unless virtual_file_exists?(target)
      @history << "less: #{args[0]}: No such file"
      return
    end
    if virtual_is_dir?(target)
      @history << "less: #{args[0]}: is a directory"
      return
    end
    file = nil
    begin
      file = File.open(target, "r")
      @less_file = file
      @less_width = @max_chars
      @less_index = []
      @less_total = less_walk(0, 0, 0, nil)
    rescue => e
      @less_file = nil
      @less_index = []
      file.close if file && !file.closed?
      @history << "less: #{e.message}"
      return
    end
    enter_less_mode(args[0])
  end

  # Walk the rows of the open less file from byte start, which is the start
  # of a row. With out nil, count every row to the end and put the start of
  # each LESS_STEP-th row into @less_index (start must then be 0); returns
  # the count. Otherwise skip skip rows and put up to want rows into out.
  #
  # The file comes in CAT_CHUNK pieces. A line is cut where its "\n" is
  # found; a line longer than what is held is cut a row at a time once more
  # than 4 bytes a character of it is there (so no character is split and
  # the row is the same as from the whole line), and what is held never
  # grows past a piece and a row.
  def less_walk(start, skip, want, out)
    f = @less_file
    mc = @less_width
    mc = 1 if mc < 1
    limit = mc * 4
    idx = @less_index
    index = out.nil?
    f.seek(start)
    row = 0
    base = start      # file offset of buf's first byte
    carry = ""
    eof = false
    until eof
      chunk = f.read(CAT_CHUNK)
      if chunk.nil? || chunk.bytesize == 0
        eof = true
        buf = carry
      else
        buf = carry.bytesize == 0 ? chunk : carry + chunk
      end
      n = buf.bytesize
      pos = 0
      while pos < n
        nl = buf.byteindex("\n", pos)
        if nl
          e = nl
          nxt = nl + 1
        elsif eof
          e = n
          nxt = n
        elsif n - pos > limit
          # A row out of a line whose end is not here yet.
          r = buf.byteslice(pos, limit)[0, mc]
          if index
            idx << base + pos if row % LESS_STEP == 0
          elsif row >= skip
            out << r
            return row + 1 if out.size >= want
          end
          row += 1
          pos += r.bytesize
          next
        else
          break
        end
        line = buf.byteslice(pos, e - pos)
        len = line.length
        nrows = len == 0 ? 1 : (len + mc - 1) / mc
        if index
          k = (LESS_STEP - row % LESS_STEP) % LESS_STEP
          while k < nrows
            idx << (k == 0 ? base + pos : base + pos + line[0, k * mc].bytesize)
            k += LESS_STEP
          end
        elsif row + nrows > skip
          k = skip > row ? skip - row : 0
          while k < nrows
            out << (len == 0 ? "" : line[k * mc, mc])
            return row + k + 1 if out.size >= want
            k += 1
          end
        end
        row += nrows
        pos = nxt
      end
      carry = pos < n ? buf.byteslice(pos, n - pos) : ""
      base += pos
    end
    row
  end

  # The rows of the less view from row first, up to count of them.
  def less_rows(first, count)
    out = []
    return out if first >= @less_total || count <= 0
    ci = first / LESS_STEP
    less_walk(@less_index[ci], first - ci * LESS_STEP, count, out)
    out
  end

  # --- Edit command ---
  #
  # `edit [-f] <file>` spawns the default editor and forwards the resolved file
  # path to it. Mirrors system_desktop's file_manager edit flow: spawn first,
  # poll for the editor PID over a few on_update ticks, then send a
  # file_select_result via the kernel so the editor opens the file.

  def cmd_edit(args)
    # -f opens the fullscreen editor ("serious mode"): same editor, whole
    # screen, other apps suspended.
    fullscreen = false
    rest = []
    args.each do |a|
      if a == "-f"
        fullscreen = true
      else
        rest << a
      end
    end
    if rest.empty?
      @history << "Usage: edit [-f] <file>"
      return
    end
    virtual_path = resolve_script_path(rest.join(' '))
    file_path = virtual_path

    # Create an empty file when the target does not exist so the editor can
    # open it as a fresh buffer rather than reporting "file not found".
    unless File.exist?(file_path)
      begin
        File.open(file_path, "w") { |f| }
        @history << "edit: created #{virtual_path}"
      rescue => e
        @history << "edit: cannot create #{virtual_path}: #{e.message}"
        return
      end
    end

    if fullscreen
      # The kernel forwards the path: this shell is suspended the moment the
      # fullscreen editor comes up, so tick_pending_edit would never fire.
      spawn_app("default/editor_fs", file_path)
    else
      spawn_app("default/editor")
      @pending_edit_path = file_path
      @pending_edit_counter = 3
    end
  end

  # Drives the deferred file-path forwarding to the just-spawned editor.
  # Called once per on_update from shell.app.rb.
  def tick_pending_edit
    return unless @pending_edit_path && @pending_edit_counter
    @pending_edit_counter -= 1
    return if @pending_edit_counter > 0

    procs = FmrbApp.ps
    editor = nil
    if procs
      i = procs.size - 1
      while i >= 0
        p = procs[i]
        if p[:name] == "FM-Editor" && p[:state] == FmrbConst::PROC_STATE_RUNNING
          editor = p
          break
        end
        i -= 1
      end
    end

    if editor
      data = {
        "cmd" => "file_select_result",
        "target_pid" => editor[:id],
        "path" => @pending_edit_path,
        "mode" => "open"
      }
      send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL, data)
      Log.info("Sent file_selected to Editor PID #{editor[:id]}: #{@pending_edit_path}")
    else
      @history << "edit: editor process not found"
      @need_full_redraw = true
    end

    @pending_edit_path = nil
    @pending_edit_counter = nil
  end

  # --- Run command ---

  def cmd_run(args)
    if args.empty?
      @history << "Usage: run <script> [args] [&]"
      return
    end

    background = (args.last == "&")
    args.pop if background

    script_args, redirect_in, redirect_out, redirect_mode = parse_redirects(args)
    if script_args.empty?
      @history << "Usage: run <script> [args] [&]"
      return
    end

    script_path = resolve_script_path(script_args.shift)
    mode = detect_run_mode(script_path)

    case mode
    when :spawn
      spawn_app(script_path)
    when :sandbox
      if background
        run_background(script_path, script_args, redirect_out, redirect_mode)
      else
        run_foreground(script_path, script_args, redirect_in, redirect_out, redirect_mode)
      end
    end
  end

  # An app (it has an .app.toml, or a "#---fmrb" comment at the top of its
  # .rb) is spawned; any other script runs in the Shell's sandbox. The
  # spawner's own reader answers (FmrbApp.app_meta), so the two agree.
  def detect_run_mode(script_path)
    FmrbApp.app_meta(script_path) ? :spawn : :sandbox
  end

  def resolve_script_path(path)
    if path.start_with?("/")
      path
    else
      if @current_dir == "/"
        "/" + path
      else
        @current_dir + "/" + path
      end
    end
  end

  def parse_redirects(args)
    script_args = []
    redirect_in = nil
    redirect_out = nil
    redirect_mode = nil

    i = 0
    while i < args.length
      case args[i]
      when "<"
        redirect_in = args[i + 1]
        i += 2
      when ">"
        redirect_out = args[i + 1]
        redirect_mode = :write
        i += 2
      when ">>"
        redirect_out = args[i + 1]
        redirect_mode = :append
        i += 2
      else
        script_args << args[i]
        i += 1
      end
    end

    [script_args, redirect_in, redirect_out, redirect_mode]
  end

  def run_foreground(script_path, script_args, redirect_in, redirect_out, redirect_mode)
    file_path = script_path

    # Read script file first
    Log.info("run_foreground: loading #{file_path}")
    script_code = nil
    begin
      f = File.open(file_path, "r")
      script_code = f.read
      f.close
    rescue => e
      append_output("Error: #{e.message}")
      return
    end

    if script_code.nil? || script_code.empty?
      append_output("Error: empty script: #{script_path}")
      return
    end

    Log.info("run_foreground: script loaded (#{script_code.size} bytes)")

    # Setup stdout
    if redirect_out
      out_path = resolve_script_path(redirect_out)
      mode = redirect_mode == :append ? "a" : "w"
      stdout_obj = File.open(out_path, mode)
    else
      stdout_obj = ShellStdout.new(self)
    end

    # Setup stdin
    if redirect_in
      in_path = resolve_script_path(redirect_in)
      stdin_obj = File.open(in_path, "r")
    else
      stdin_obj = ShellStdin.new(self)
    end

    old_stdout = $stdout
    old_stdin = $stdin

    begin
      $stdout = stdout_obj
      $stdin = stdin_obj
      @fg_sandbox = Sandbox.new("run")
      Log.info("run_foreground: compiling script")
      unless @fg_sandbox.compile(script_code)
        $stdout = old_stdout
        append_output("Error: compile failed: #{script_path}")
        return
      end
      Log.info("run_foreground: executing")
      @fg_sandbox.execute
      @fg_sandbox.wait(timeout: nil)
      Log.info("run_foreground: finished (state=#{@fg_sandbox.state})")
      if error = @fg_sandbox.error
        $stdout = old_stdout
        append_output("Error: #{error.message}")
      end
    rescue => e
      $stdout = old_stdout
      append_output("Error: #{e.message}")
    ensure
      stdout_obj.flush if stdout_obj.respond_to?(:flush)
      stdout_obj.close if redirect_out && stdout_obj.respond_to?(:close)
      stdin_obj.close if redirect_in && stdin_obj.respond_to?(:close)
      $stdout = old_stdout
      $stdin = old_stdin
      @fg_sandbox = nil
      @script_input_line = nil
      @need_full_redraw = true
    end
  end

  def run_background(script_path, script_args, redirect_out, redirect_mode)
    file_path = script_path

    # Read script file first (before spawning task)
    script_code = nil
    begin
      f = File.open(file_path, "r")
      script_code = f.read
      f.close
    rescue => e
      append_output("Error: #{e.message}")
      return
    end

    if script_code.nil? || script_code.empty?
      append_output("Error: empty script: #{script_path}")
      return
    end

    job_id = @jobs.length

    job_entry = {
      :name => script_path,
      :state => :running,
      :sandbox => nil,
      :task => nil
    }
    @jobs << job_entry

    app_self = self
    code = script_code
    rout = redirect_out
    rmode = redirect_mode

    job_entry[:task] = Task.new(name: "bg_#{job_id}", priority: 50) do
      if rout
        out_path = app_self.resolve_script_path(rout)
        mode = rmode == :append ? "a" : "w"
        stdout_obj = File.open(out_path, mode)
      else
        stdout_obj = ShellStdout.new(app_self)
      end

      old_stdout = $stdout
      old_stdin = $stdin
      begin
        $stdout = stdout_obj
        $stdin = nil
        sandbox = Sandbox.new("bg")
        job_entry[:sandbox] = sandbox
        if sandbox.compile(code)
          sandbox.execute
          sandbox.wait(timeout: nil)
        else
          app_self.append_output("[#{job_id}] Error: compile failed")
        end
        if error = sandbox.error
          app_self.append_output("[#{job_id}] Error: #{error.message}")
        end
      rescue => e
        app_self.append_output("[#{job_id}] Error: #{e.message}")
      ensure
        stdout_obj.flush if stdout_obj.respond_to?(:flush)
        stdout_obj.close if rout && stdout_obj.respond_to?(:close)
        $stdout = old_stdout
        $stdin = old_stdin
        # Preserve :killed if cmd_kill_job already marked it; otherwise mark done
        job_entry[:state] = :done unless job_entry[:state] == :killed
        app_self.append_output("[#{job_id}] #{job_entry[:state] == :killed ? 'Stopped' : 'Done'}: #{job_entry[:name]}")
      end
    end

    @history << "[#{job_id}] Running: #{script_path}"
  end

  # Open a file the way the association table says to (FmrbAssoc): "run"
  # spawns the file itself, "edit" opens the editor, and an app path spawns
  # that app with the file handed to it. `run` stays what it always was -- the
  # user naming the action -- and this is the one that asks the table.
  def cmd_open(args)
    if args.empty?
      @history << "Usage: open <file>   (uses /etc/associations.toml)"
      return
    end
    arg = args[0]
    path = if arg.start_with?("/")
             arg
           elsif @current_dir == "/"
             "/#{arg}"
           else
             "#{@current_dir}/#{arg}"
           end
    unless File.exist?(path)
      @history << "open: no such file: #{args[0]}"
      return
    end
    action = FmrbAssoc.resolve(path)
    if action == FmrbAssoc::RUN
      spawn_app(path)
    elsif action == FmrbAssoc::EDIT
      spawn_app("default/editor", path)
    else
      spawn_app(action, path)
    end
  end

  # --- Process / Job management ---

  def cmd_ps
    # Kernel-managed tasks (FmrbApp.ps). Type "user" ones can be ended with
    # `kill <pid>`; kernel and system tasks hold the machine up and cannot.
    @history << "Tasks (kernel-managed, 'user' can be killed):"
    @history << " PID TYPE    STATE     ENGINE NAME"
    procs = FmrbApp.ps
    my_pid = FmrbApp.pid
    i = 0
    while i < procs.size
      p = procs[i]
      state = STATE_NAMES[p[:state]] || "?"
      type = TYPE_NAMES[p[:type]] || "?"
      engine = ENGINE_NAMES[p[:vm_type]] || "?"
      # " (this)", not " (this shell)": with the ENGINE column a longer mark
      # wrapped in the shell's 47-column default window.
      mark = p[:id] == my_pid ? " (this)" : ""
      @history << "  #{p[:id]}  #{type.ljust(7)} #{state.ljust(9)} #{engine.ljust(6)} #{p[:name]}#{mark}"
      i += 1
    end

    # Sandbox background jobs. JOB ids are shell-local; use `kill_job <id>`.
    @history << "Jobs (sandbox bg, use 'kill_job <id>'):"
    if @jobs.size == 0
      @history << "  (none)"
    else
      @history << " JOB STATE   NAME"
      j = 0
      while j < @jobs.size
        job = @jobs[j]
        @history << "  #{j}  #{job[:state].to_s.ljust(7)} #{job[:name]}"
        j += 1
      end
    end

    # The services living inside the host task, as child rows.
    #
    # Asked for here and printed from on_control when the answers arrive --
    # the same shape as `kill`, and for the same reason: this runs on the
    # app's own callback, so waiting here would stop the very loop the answer
    # has to come back through. Last in the output for that reason too: the
    # rows land a frame or two after everything above them. Nothing is asked
    # on a machine with no host, so a plain `ps` there says nothing new.
    if svc_host_running?
      # Kept inside the shell's 47-column default window: a longer line wraps
      # and the child rows below it stop reading as a list.
      @history << "Services (kill <name> stops one):"
      svc_request("list", nil, false)
    end
  end

  # Ask a running app to end. The kernel does the asking (it is the one that
  # knows who requested it, and it refuses anything but a user task and the
  # requester itself); the checks here are only so a mistake is answered at
  # once instead of a tick later. The answer to the request arrives as a
  # "kill_result" control message (on_control in shell.app.rb).
  def cmd_kill(args)
    if args.empty?
      @history << "Usage: kill <pid>      (PID from ps, type user)"
      @history << "       kill <service>  (name from ps, stops it in the host)"
      return
    end
    # A pid is a number; anything else is a service name. Services have no pid
    # of their own, so this is the only way to address one -- and killing the
    # host itself is still `kill <pid>`, which is the difference the two forms
    # are meant to keep.
    unless numeric?(args[0])
      cmd_kill_service(args[0])
      return
    end
    pid = args[0].to_i
    procs = FmrbApp.ps
    target = nil
    i = 0
    while i < procs.size
      target = procs[i] if procs[i][:id] == pid
      i += 1
    end
    if target.nil?
      @history << "kill: no such task: #{args[0]}"
      return
    end
    if target[:type] != PROC_TYPE_USER
      @history << "kill: #{TYPE_NAMES[target[:type]] || "?"} tasks cannot be killed: #{target[:name]}"
      return
    end
    if pid == FmrbApp.pid
      @history << "kill: this is the shell itself; close its window instead"
      return
    end
    data = { "cmd" => "kill", "pid" => pid }
    sent = send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL, data)
    @history << "kill: could not reach the kernel" unless sent
  end

  # Write a running app to a checkpoint image and close it (doc/checkpoint);
  # with -r the kernel starts the image again at once. Asked the same way as
  # the debug server asks (FmrbApp.checkpoint): the kernel asks the
  # app, which writes the image at a safe point. Only an app on the mruby VM
  # whose .app.toml says movable = true can be written; any other is refused
  # and goes on. The answer arrives as a "checkpoint_result" control message
  # (on_control in shell.app.rb).
  def cmd_checkpoint(args)
    restart = false
    pid_arg = nil
    i = 0
    while i < args.size
      if args[i] == "-r"
        restart = true
      else
        pid_arg = args[i]
      end
      i += 1
    end
    unless numeric?(pid_arg)
      @history << "Usage: checkpoint [-r] <pid>   (PID from ps; -r: start it again)"
      return
    end
    pid = pid_arg.to_i
    if pid == FmrbApp.pid
      @history << "checkpoint: this is the shell itself"
      return
    end
    why = FmrbApp.checkpoint(pid, restart: restart)
    if why
      @history << "checkpoint: PID #{pid}: #{why}"
      return
    end
    @ckpt_restart[pid] = restart
    @history << "checkpoint: asked PID #{pid} for its image"
  end

  # Move a running app to another machine over Asterism (doc/checkpoint F5),
  # named by its Asterism node ID. The kernel asks that machine first whether
  # its build has what the app calls, has the app write its image and hold,
  # carries it there and closes it here once it is up there; otherwise the
  # app goes on here. The answer arrives as "checkpoint_result" with "to".
  #
  # The app is a PID (all digits) or a name: the PID changes with every move,
  # so a name is what one remembers. A name is matched, ignoring ASCII case,
  # against the name ps shows (the .app.toml app_screen_name, which is also
  # what an image keeps across a move). The .app.toml app_handle_name is not
  # in the kernel's task list, so it is not matched. The node is the last
  # word and a name may have spaces (amove Ckpt Counter <node>): the shell
  # has no quoting.
  def cmd_move(args)
    if args.size < 2 || (args.size > 2 && numeric?(args[0]))
      @history << "Usage: amove <pid|name> <node>   (PID or name from ps; node: the other machine's Asterism node ID)"
      return
    end
    node = args[args.size - 1]
    if numeric?(args[0])
      pid = args[0].to_i
    else
      name = args[0]
      i = 1
      while i < args.size - 1
        name = name + " " + args[i]
        i += 1
      end
      pid = move_target_by_name(name)
      return if pid < 0
    end
    if pid == FmrbApp.pid
      @history << "amove: this is the shell itself"
      return
    end
    why = FmrbApp.move(pid, node)
    if why
      @history << "amove: PID #{pid}: #{why}"
      return
    end
    @history << "amove: asked to move PID #{pid} to #{node}"
  end

  # The PID of the one user task ps shows under +name+, or -1 after saying
  # why (an Integer either way, which keeps Spinel's types narrow): none, or several (listed with their PIDs, so one can be picked). A
  # task on its way out (stopping, e.g. the one just moved away) is left out.
  def move_target_by_name(name)
    procs = FmrbApp.ps
    found = []
    i = 0
    while i < procs.size
      p = procs[i]
      if p[:type] == PROC_TYPE_USER && p[:state] != FmrbConst::PROC_STATE_STOPPING &&
         same_name_ci?(p[:name].to_s, name)
        found << p
      end
      i += 1
    end
    if found.size == 1
      return found[0][:id]
    end
    if found.empty?
      line = "amove: no running app named #{name} (see ps)"
      Log.info(line)
      @history << line
      return -1
    end
    @history << "amove: #{found.size} apps are named #{name}; give the PID:"
    pids = ""
    i = 0
    while i < found.size
      p = found[i]
      mark = p[:id] == FmrbApp.pid ? " (this shell)" : ""
      @history << "  #{p[:id]}  #{p[:name]}#{mark}"
      pids = pids.empty? ? p[:id].to_s : pids + " " + p[:id].to_s
      i += 1
    end
    # One line in the log as well, for the tools that read it.
    Log.info("amove: #{found.size} apps are named #{name}, PIDs #{pids}; not moved")
    -1
  end

  # Equal, ignoring the case of ASCII letters (other bytes, such as a
  # Japanese name's, must be the same). Byte by byte, so nothing is built.
  def same_name_ci?(a, b)
    return false unless a.bytesize == b.bytesize
    i = 0
    while i < a.bytesize
      x = a.getbyte(i)
      y = b.getbyte(i)
      x += 32 if x >= 65 && x <= 90
      y += 32 if y >= 65 && y <= 90
      return false unless x == y
      i += 1
    end
    true
  end

  # anodes (doc/asterism_file_transfer): the machines on Asterism, the way
  # the Receiving app's Nearby finds them -- this shell connects as itself
  # through FmrbAsterism::Link (the machine's settings) and reads
  # link.conn.nodes, which is filled from the liveliness of what is on the
  # network. anodes info <node> adds what that machine tells about itself:
  # its profile (@profile), its applications and their status (@profile?status), the
  # objects they expose, and whether its transfer app's inbox is up (the
  # door files and moved apps come in by). Connecting takes a moment (a TLS
  # handshake 10-20 s on a board), so the answer comes from tick_anodes;
  # the connection is closed once it has not been asked for a while.
  #
  #   anodes [list]        this machine (marked) and the others seen now
  #   anodes info <node>   one of them
  def cmd_anodes(args)
    sub = args.empty? ? "list" : args[0]
    if sub == "list" && args.size <= 1
      info = nil
    elsif sub == "info" && args.size == 2
      info = args[1]
    else
      @history << "Usage: anodes [list] | anodes info <node>   (node: an Asterism node ID from anodes)"
      return
    end
    if @an_pending
      @history << "anodes: still looking; wait for the answer"
      return
    end
    unless Object.const_defined?(:FmrbAsterism) && Object.const_defined?(:Asterism)
      @history << "anodes: this build has no Asterism"
      return
    end
    st = FmrbAsterism.settings
    if st.error
      @history << "anodes: not on Asterism: #{st.error}"
      @history << "  #{st.node} (this machine)"
      return
    end
    link = @an_link
    if link && (link.state == :failed || link.state == :lost || link.state == :closed)
      link.close
      link = nil
    end
    unless link
      # One name per shell: two shells on a machine would otherwise refuse
      # each other ("already on the network").
      link = FmrbAsterism::Link.new(self, "shell-#{FmrbApp.pid}", tag: "anodes", retry_ms: nil)
      @an_link = link
    end
    @an_info = info
    @an_pending = true
    @an_since = Machine.board_millis
    if link.connected?
      @an_ready_at = @an_since
    else
      @an_ready_at = nil
      @history << "anodes: connecting to Asterism..."
    end
  end

  # FmrbAsterism::Link calls it after a connect. The others' liveliness comes
  # in over the next polls, so the list is read a moment later.
  def link_up(link)
    @an_ready_at = Machine.board_millis + ANODES_SETTLE_MS
  end

  # Once per on_update: keeps the connection polled, answers a pending
  # anodes, and closes the connection when it has not been asked for a while.
  def tick_anodes
    link = @an_link
    return unless link
    now = Machine.board_millis
    link.update
    unless @an_pending
      if now - @an_since > ANODES_KEEP_MS
        link.close
        @an_link = nil
      end
      return
    end
    if link.connected?
      return if @an_ready_at.nil? || now < @an_ready_at
      @an_pending = false
      @an_since = now
      unless link.up?
        # The session is there but the router is not answering: Zenoh is
        # opening it again, and the list would hold only this machine.
        append_output("anodes: the router does not answer now (reconnecting)")
        append_output("  #{link.node} (this machine)")
        return
      end
      begin
        @an_info ? anodes_info(link, @an_info) : anodes_list(link)
      rescue => e
        append_output("anodes: #{e.message}")
      end
      return
    end
    st = link.state
    if st == :failed || st == :lost || st == :closed || now - @an_since > ANODES_CONNECT_MS
      @an_pending = false
      why = link.reason.to_s
      append_output("anodes: could not connect to Asterism (#{why.empty? ? st.to_s : why})")
      append_output("  #{link.node} (this machine)")
    end
  end

  def anodes_list(link)
    own = link.node.to_s
    all = link.conn.nodes
    append_output("anodes: #{all.size} machine(s) on Asterism")
    i = 0
    while i < all.size
      n = all[i].to_s
      words = anodes_profile_words(anodes_profile(link, n, own))
      line = "  #{n}"
      line += "  #{words}" unless words.empty?
      line += " (this machine)" if n == own
      append_output(line)
      i += 1
    end
  end

  def anodes_info(link, node)
    own = link.node.to_s
    net = link.conn
    all = net.nodes
    unless all.include?(node)
      append_output("anodes: no node #{node} is visible (anodes lists them)")
      return
    end
    append_output(node == own ? "#{node} (this machine)" : node)
    pr = anodes_profile(link, node, own)
    if pr
      words = []
      ["name", "kind", "host", "protocol"].each { |k| words << "#{k}=#{pr[k]}" if pr.key?(k) }
      append_output("  profile: #{words.join(', ')}") unless words.empty?
    end
    apps = net.apps("#{node}/*")
    append_output("  apps: none") if apps.empty?
    inbox = false
    i = 0
    while i < apps.size
      app = apps[i].to_s.split("/")[1].to_s
      i += 1
      line = "  #{app}"
      st = anodes_status(link, node, app)
      line += "  status: #{st.map { |k, v| "#{k}=#{v}" }.join(', ')}" if st && !st.empty?
      append_output(line)
      objs = net.each("#{node}/#{app}/*").map { |px| px.asterism_path.to_s.split("/")[2].to_s }
      append_output("    objects: #{objs.join(', ')}") unless objs.empty?
      inbox = true if app == "transfer" && objs.include?("inbox")
    end
    if inbox
      append_output("  transfer: inbox up (takes files and apps from whom it allows)")
    else
      append_output("  transfer: no inbox (takes no files or apps now)")
    end
  end

  # A node's profile without its icon (this machine's from here), or nil
  # when it does not answer.
  def anodes_profile(link, node, own)
    return link.conn.profile if node == own
    link.conn.profile_of(node, icon: false, timeout_ms: ANODES_ASK_MS)
  rescue
    nil
  end

  def anodes_status(link, node, app)
    link.conn.status_of(node, app, timeout_ms: ANODES_ASK_MS)
  rescue
    nil
  end

  # "Moku, sdl, family_mruby": the profile's name, where it runs and what
  # runs it, the ones it has.
  def anodes_profile_words(pr)
    return "" unless pr
    words = []
    ["name", "host", "kind"].each { |k| words << pr[k].to_s if pr[k] && !pr[k].to_s.empty? }
    words.join(", ")
  end

  # Send a file to another machine over Asterism (doc/asterism_file_transfer
  # T2), named by its Asterism node ID: it is placed under that machine's
  # /home/inbox/ when its receive.toml takes files from this one ([file]
  # from), or under its SD card's /sd/inbox/ with -s (--sd; a machine with
  # no card refuses it). A file of the same name there stays and this one
  # gets a name of its own, unless -o (overwrite). The transfer app does the sending
  # (FmrbTransfer); its progress and end come back as messages, shown by
  # tick_send. One at a time from here; asend -c stops it.
  #
  # asend on|off (doc/window_menu M2): the send switch in receive.toml
  # (send_enabled), beside areceive on|off. On keeps the transfer app on the
  # network with the list of the machines there, which the window menu's
  # Send to shows at once; off lets it end (unless receiving keeps it).
  # asend alone says how it stands. Sending a file or amove does not need it.
  def cmd_send(args)
    if args == ["-l"]
      list_receivers
      return
    end
    if args.empty? || args == ["on"] || args == ["off"]
      send_switch(args.empty? ? nil : args[0] == "on")
      return
    end
    if args == ["-c"]
      if @send_rq && @xfer && @xfer.cancel(@send_rq)
        @history << "asend: stopping #{@send_path}"
      else
        @history << "asend: nothing is being sent"
      end
      return
    end
    over = false
    sd = false
    as_app = false
    rest = []
    i = 0
    while i < args.size
      if args[i] == "-a" || args[i] == "--app"
        as_app = true
      elsif args[i] == "-o"
        over = true
      elsif args[i] == "-s" || args[i] == "--sd"
        sd = true
      else
        rest << args[i]
      end
      i += 1
    end
    unless rest.size == 2
      @history << "Usage: asend <node> <file> [-o] [-s]   (node: the other machine's Asterism node ID; -o: overwrite; -s: to its SD card)"
      return
    end
    if @send_rq && @xfer && !@xfer.done?(@send_rq)
      @history << "asend: #{@send_path} is still being sent (asend -c stops it)"
      return
    end
    path = resolve_virtual_path(rest[1])
    if as_app
      send_app(rest[0], path, over)
      return
    end
    unless File.exist?(path) && !File.directory?(path)
      @history << "asend: no such file: #{rest[1]}"
      return
    end
    begin
      unless @xfer
        require "/usr/share/transfer/fmrb_transfer"
        @xfer = FmrbTransfer.new(self)
      end
      @send_rq = @xfer.send_file(rest[0], path, overwrite: over, sd: sd)
    rescue => e
      @history << "asend: #{e.message}"
      return
    end
    @send_path = path
    @send_to = rest[0]
    @send_shown = 0
    @send_app = false
    @send_inbox = sd ? "/sd/inbox" : "/home/inbox"
    @history << "asend: #{path} to #{rest[0]}#{sd ? ' (SD card)' : ''}#{over ? ' (overwrite)' : ''}"
  end

  # asend -a <node> <app> [-o] (doc/wasm_apps W6): the app (its folder, or
  # its program with the files of its name beside it) installed on that
  # machine as /app/usr/<name>/, when it takes apps from this one ([app]
  # from in its receive.toml) and its owner says yes (unless install =
  # "auto" there).
  def send_app(to, path, over)
    unless File.exist?(path) || Dir.exist?(path)
      @history << "asend: no such app: #{path}"
      return
    end
    begin
      unless @xfer
        require "/usr/share/transfer/fmrb_transfer"
        @xfer = FmrbTransfer.new(self)
      end
      @send_rq = @xfer.send_app(to, path, overwrite: over)
    rescue => e
      @history << "asend: #{e.message}"
      return
    end
    @send_path = path
    @send_to = to
    @send_shown = 0
    @send_app = true
    @history << "asend: installing #{path} on #{to}#{over ? ' (replacing the one there)' : ''}; its owner may be asked"
  end

  # asend on|off, or asend alone (on: nil): the send switch.
  def send_switch(on)
    begin
      require "/usr/share/transfer/receive_conf"
    rescue => e
      @history << "asend: #{e.message}"
      return
    end
    if on.nil?
      st = FmrbReceiveConf.send_enabled? ? "on" : "off"
      @history << "asend: sending is #{st} (#{FmrbReceiveConf.path || FmrbReceiveConf::SYS_PATH}): the window menu's Send to #{st == 'on' ? 'lists the machines' : 'is greyed'}"
      @history << "Usage: asend <node> <file> [-o] [-s] | asend on|off | asend -l | asend -c"
      return
    end
    begin
      written = FmrbReceiveConf.set_send_enabled(on)
      said = FmrbReceiveConf.tell_transfer(self, on || FmrbReceiveConf.enabled?)
      @history << "asend: sending is #{on ? 'on' : 'off'}#{written ? " (written to #{FmrbReceiveConf::PATH})" : ' (it was already)'}"
      @history << "asend: the transfer app is started" if said == :started
      @history << "asend: the transfer app ends once what is coming in is in" if said == :stopping
    rescue ArgumentError => e
      @history << "asend: #{e.message}"
    end
  end

  # asend -l: who may send files (and apps) to this machine, from its
  # receive.toml: the senders written by hand and the ones the console sent
  # (doc/asterism_file_transfer T6).
  def list_receivers
    begin
      require "/usr/share/transfer/receive_conf"
      FmrbReceiveConf.lines.each { |l| @history << "asend: #{l}" }
    rescue => e
      @history << "asend: #{e.message}"
    end
  end

  # areceive (doc/asterism_file_transfer T7): whether this machine receives
  # files and apps over Asterism, and from whom -- the same receive.toml and
  # the same way of changing it as the Receiving app (FmrbReceiveConf).
  #
  #   areceive                          the switch, the file read, the lists
  #   areceive on | off                 the switch (on starts the transfer
  #                                     app; off lets it end once idle)
  #   areceive allow|deny KIND NODE     KIND file or checkpoint; NODE a node
  #                                     ID or pattern, '*' everyone on the
  #                                     network (the owner's trusted members)
  #
  # Changes go to /home/asterism/receive.toml (made from the system's copy
  # the first time), only when the text changes; the console's part of the
  # file is never changed here.
  def cmd_areceive(args)
    begin
      require "/usr/share/transfer/receive_conf"
    rescue => e
      @history << "areceive: #{e.message}"
      return
    end
    if args.empty?
      FmrbReceiveConf.lines.each { |l| @history << "areceive: #{l}" }
      return
    end
    op = args[0]
    begin
      if (op == "on" || op == "off") && args.size == 1
        on = op == "on"
        written = FmrbReceiveConf.set_enabled(on)
        # sending on keeps the transfer app up as well (asend on|off)
        said = FmrbReceiveConf.tell_transfer(self, on || FmrbReceiveConf.send_enabled?)
        @history << "areceive: receiving is #{op}#{written ? " (written to #{FmrbReceiveConf::PATH})" : ' (it was already)'}"
        @history << "areceive: the transfer app is started" if said == :started
        @history << "areceive: the transfer app ends once what is coming in is in" if said == :stopping
      elsif op == "install" && args.size == 2
        written = FmrbReceiveConf.set_install_mode(args[1])
        how = args[1] == "auto" ? "installed without asking when the sender has a certificate (tls/), else after asking" : "installed after asking the owner"
        @history << "areceive: apps sent here are #{how}#{written ? " (written to #{FmrbReceiveConf::PATH})" : ' (it was so already)'}"
        if args[1] == "auto"
          @history << "areceive: note: the machines in the app list connected with a certificate may now install apps here without asking"
        end
      elsif (op == "allow" || op == "deny") && args.size == 3
        kind = args[1]
        node = unquoted(args[2])
        if op == "allow"
          written = FmrbReceiveConf.allow(kind, node)
          @history << (written ? "areceive: #{kind} from #{node} allowed" : "areceive: #{node} is in the #{kind} list already")
          if node == FmrbReceiveConf::ANYONE
            what = kind == "checkpoint" ? "move apps" : (kind == "app" ? "install apps" : "send files")
            @history << "areceive: note: everyone on the network may now #{what} here"
          end
        else
          FmrbReceiveConf.deny(kind, node)
          @history << "areceive: #{kind} from #{node} no longer allowed"
        end
        @history << "areceive: receiving is off; areceive on to take anything" unless FmrbReceiveConf.enabled?
      else
        @history << "Usage: areceive [on|off] | areceive allow|deny <file|checkpoint|app> <node> | areceive install ask|auto   (node: an Asterism node ID or pattern, '*' everyone on the network)"
      end
    rescue ArgumentError => e
      @history << "areceive: #{e.message}"
    end
  end

  # A word with the quotes around it taken off ('*' as typed for a shell).
  def unquoted(w)
    s = w.to_s
    if s.length >= 2 && ((s.start_with?("'") && s.end_with?("'")) || (s.start_with?("\"") && s.end_with?("\"")))
      return s[1, s.length - 2].to_s
    end
    s
  end

  # Called once per on_update from shell.app.rb: the progress of the file
  # being sent, a line each quarter, and its end.
  def tick_send
    return unless @send_rq && @xfer
    @xfer.update
    st = @xfer.status(@send_rq)
    return unless st
    state = st["state"]
    if state == "done"
      if @send_app
        append_output("asend: #{@send_path} is installed on #{@send_to} as #{st["name"]}")
      else
        append_output("asend: #{@send_path} is in #{@send_to}'s #{@send_inbox} as #{st["name"]}")
      end
      @xfer.forget(@send_rq)
      @send_rq = nil
      return
    end
    if state == "failed"
      append_output("asend: #{@send_path} #{@send_app ? 'not installed' : 'not sent'} (#{st["reason"]})")
      @xfer.forget(@send_rq)
      @send_rq = nil
      return
    end
    size = st["size"].to_i
    if state == "sending" && size > 0
      q = st["sent"].to_i * 4 / size
      if q > @send_shown && q < 4
        @send_shown = q
        append_output("asend: #{st["sent"]} of #{size} bytes")
      end
    end
  end

  # The kernel's answer to cmd_checkpoint: the image's path, or why the app
  # would not be written (it goes on then). With "to", the answer to cmd_move:
  # where it went on (its PID there, the methods that build lacks), or why it
  # stayed.
  def handle_checkpoint_result(msg)
    pid = msg["pid"]
    if msg["to"]
      to = msg["to"]
      line = if msg["ok"]
               lacks = msg["missing"].to_s
               "amove: PID #{pid} moved to #{to} (PID #{msg["there"]} there)" +
                 (lacks.empty? ? "" : "; it lacks: #{lacks}")
             else
               "amove: PID #{pid} stayed (#{msg["reason"]})"
             end
      Log.info(line)
      append_output(line)
      return
    end
    restart = @ckpt_restart.delete(pid)
    Log.info("checkpoint: PID #{pid}: #{msg["ok"] ? "wrote #{msg["path"]}" : "refused (#{msg["reason"]})"}")
    if msg["ok"]
      path = msg["path"]
      if restart
        append_output("checkpoint: PID #{pid} wrote #{path}; starting it again")
      else
        append_output("checkpoint: PID #{pid} wrote #{path} and closed (restore #{path})")
      end
    else
      append_output("checkpoint: PID #{pid} refused (#{msg["reason"]})")
    end
  end

  # Start an app from a checkpoint image: the kernel spawns the .ckpt, and the
  # app goes on from where it was written.
  def cmd_restore(args)
    if args.empty?
      @history << "Usage: restore <image.ckpt>   (checkpoint writes /tmp/<name>.ckpt)"
      return
    end
    arg = args[0]
    path = if arg.start_with?("/")
             arg
           elsif @current_dir == "/"
             "/#{arg}"
           else
             "#{@current_dir}/#{arg}"
           end
    unless path.end_with?(".ckpt")
      @history << "restore: not a checkpoint image (.ckpt): #{arg}"
      return
    end
    unless File.exist?(path)
      @history << "restore: no such file: #{arg}"
      return
    end
    spawn_app(path)
  end

  def numeric?(str)
    return false if str.nil? || str.empty?
    i = 0
    while i < str.length
      b = str.getbyte(i)
      return false if b < 48 || b > 57
      i += 1
    end
    true
  end

  def cmd_kill_service(name)
    svc_request("stop", name, true)
  end

  # `svc list` / `svc start` / `svc enable` / `svc disable`.
  #
  # Two pairs, and the difference between them is the point:
  #   start / stop (= kill <name>) act on THIS session. A reboot undoes them.
  #   enable / disable are remembered in /home/services_state.toml and so
  #     survive a reboot. disable also stops it now; enable also starts it now.
  def cmd_svc(args)
    sub = args.empty? ? "" : args[0]
    case sub
    when "list"
      svc_request("list", nil, true)
    when "start", "stop", "enable", "disable"
      if args.size < 2
        @history << "Usage: svc #{sub} <name>   (name from ps or svc list)"
        return
      end
      svc_request(sub, args[1], true)
    else
      @history << "Usage: svc list"
      @history << "       svc start <name>      - run it again, this session"
      @history << "       svc enable <name>     - and at every boot from now"
      @history << "       svc disable <name>    - stop it, this boot and after"
      @history << "  (kill <name> stops one for this session only)"
    end
  end

  # ---- Service host: requests and the answers they come back as ----
  #
  # The host answers on a topic named after this pid, so several tools can ask
  # at once and nobody has to be told who asked.

  def svc_reply_topic
    @svc_reply_topic = "svc/re/#{FmrbApp.pid}" unless @svc_reply_topic
    @svc_reply_topic
  end

  # Is the host up at all? Asked before `ps` sends anything, so a machine with
  # no services stays quiet instead of reporting a timeout every time.
  def svc_host_running?
    procs = FmrbApp.ps
    return false unless procs
    i = 0
    while i < procs.size
      p = procs[i]
      return true if p[:name] == SVC_HOST_NAME && p[:state] != FmrbConst::PROC_STATE_FREE
      i += 1
    end
    false
  end

  # +loud+ decides what happens when nothing answers: a command the user typed
  # about services should say so, a `ps` that threw in a list request should
  # not turn into an error report.
  def svc_request(cmd, name, loud)
    unless @svc_subscribed
      subscribe(svc_reply_topic)
      @svc_subscribed = true
    end
    req = { "cmd" => cmd, "reply_to" => svc_reply_topic }
    req["name"] = name if name
    unless publish(SVC_CTL_TOPIC, req)
      @history << "svc: could not reach the kernel"
      return
    end
    budget = cmd == "enable" ? SVC_ENABLE_TIMEOUT_MS : SVC_REPLY_TIMEOUT_MS
    @svc_wait_until = Machine.board_millis + budget
    @svc_wait_loud = loud
    @svc_wait_cmd = cmd
  end

  # Called once per on_update from shell.app.rb, like tick_pending_edit.
  # A subscribe that has not taken effect yet, or a host that died between the
  # process list and the request, would otherwise leave the user waiting for
  # an answer that is never coming.
  def tick_svc_wait
    return unless @svc_wait_until
    return if Machine.board_millis < @svc_wait_until
    loud = @svc_wait_loud
    @svc_wait_until = nil
    @svc_wait_loud = nil
    @svc_wait_cmd = nil
    append_output("svc: services host not running") if loud
  end

  # One answer from the host. "svc" rows arrive one per message (a message
  # payload is 176 bytes, which the whole list does not fit in), and "svc_end"
  # closes the list.
  def handle_svc_reply(msg)
    @svc_wait_until = nil
    @svc_wait_loud = nil
    case msg["cmd"]
    when "svc"
      s = msg["svc"]
      return unless s
      # ASCII only: the shell measures its columns in 6px cells, and a
      # box-drawing character would be drawn 8px wide by the fallback font,
      # putting the rest of the row out of step with the ones above it.
      counts = "t=#{s["ticks"]} ev=#{s["events"]} err=#{s["errors"]}"
      counts = "#{counts} wk=#{s["wakes"]}" if s["wakes"] && s["wakes"] != 0
      line = "  +- #{s["name"].to_s.ljust(12)} #{s["origin"]} " \
             "#{s["state"].to_s.ljust(8)} #{counts}"
      append_output(line)
    when "svc_end"
      append_output("  (no services)") if msg["count"] == 0
    when "svc_result"
      if msg["ok"]
        append_output("svc: #{msg["name"]} ok")
      else
        append_output("svc: #{msg["name"]} refused (#{msg["err"]})")
      end
    end
  end

  # Kernel answer to cmd_kill. "ok" means the app was asked; it ends itself
  # when it next reads its queue, so `ps` is what confirms it is gone.
  def handle_kill_result(msg)
    pid = msg["pid"]
    if msg["ok"]
      append_output("kill: asked PID #{pid} (#{msg["info"]}) to end")
    else
      append_output("kill: PID #{pid} refused (#{msg["info"]})")
    end
  end

  def cmd_kill_job(args)
    if args.empty?
      @history << "Usage: kill_job <job_id>"
      return
    end
    job_id = args[0].to_i
    if job_id < @jobs.size
      job = @jobs[job_id]
      if job[:state] == :running && job[:sandbox]
        job[:sandbox].stop
        job[:state] = :killed
        @history << "[#{job_id}] Killed: #{job[:name]}"
      else
        @history << "[#{job_id}] Not running"
      end
    else
      @history << "kill_job: no such job: #{job_id}"
    end
  end

  # --- Tab completion ---

  def handle_tab
    # Tab completion: complete file/directory names
    parts = @current_line.split(" ")

    # Determine the prefix to complete
    if parts.size >= 2
      prefix = parts.last
    elsif parts.size == 1 && @current_line.end_with?(" ")
      prefix = ""
    else
      return  # Nothing to complete
    end

    # Split prefix into directory part and name part
    # e.g. "sub/foo" -> search_dir="sub", name_prefix="foo"
    # e.g. "foo"     -> search_dir="", name_prefix="foo"
    # e.g. ""        -> search_dir="", name_prefix=""
    last_slash = prefix.rindex("/")
    if last_slash
      dir_part = prefix[0..last_slash]   # includes trailing /
      name_prefix = prefix[(last_slash + 1)..-1] || ""
    else
      dir_part = ""
      name_prefix = prefix
    end

    # Resolve search directory
    if dir_part.empty?
      search_virtual = @current_dir
    elsif dir_part.start_with?("/")
      search_virtual = dir_part
    else
      search_virtual = @current_dir == "/" ? "/#{dir_part}" : "#{@current_dir}/#{dir_part}"
    end

    # List entries matching name_prefix
    begin
      dir = Dir.open(search_virtual)
      candidates = []
      while (entry = dir.read)
        next if entry == "." || entry == ".."
        if name_prefix.empty? || entry.start_with?(name_prefix)
          # Check if entry is a directory
          entry_virtual = search_virtual == "/" ? "/#{entry}" : "#{search_virtual}/#{entry}"
          is_dir = false
          begin
            d = Dir.open(entry_virtual)
            d.close
            is_dir = true
          rescue
          end
          candidates << { :name => entry, :dir => is_dir }
        end
      end
      dir.close
    rescue
      return
    end

    return if candidates.empty?

    if candidates.size == 1
      # Single match: complete it
      c = candidates[0]
      completed = dir_part + c[:name]
      completed += "/" if c[:dir]
      if prefix.empty?
        @current_line += completed
      else
        parts[-1] = completed
        @current_line = parts.join(" ")
      end
      @need_line_redraw = true
    else
      # Multiple matches: extend to longest common prefix if any
      common = candidates[0][:name]
      i = 1
      while i < candidates.size
        name = candidates[i][:name]
        # Shrink common to the shared prefix with name
        max_len = common.length < name.length ? common.length : name.length
        j = 0
        while j < max_len && common[j] == name[j]
          j += 1
        end
        common = common[0...j]
        break if common.empty?
        i += 1
      end

      if common.length > name_prefix.length
        # Extend the input up to the common prefix (no trailing slash, since it's not a complete name)
        completed = dir_part + common
        if prefix.empty?
          @current_line += completed
        else
          parts[-1] = completed
          @current_line = parts.join(" ")
        end
        @need_line_redraw = true
      else
        # No further extension possible: show candidates
        append_output(@prompt + @current_line)
        i = 0
        while i < candidates.size
          c = candidates[i]
          label = c[:dir] ? "#{c[:name]}/" : c[:name]
          append_output("  #{label}")
          i += 1
        end
        @need_full_redraw = true
      end
    end
  end

  # --- create_app: generate app from template ---

  TEMPLATE_RB_PATH   = "/usr/share/template/app.rb.template"
  TEMPLATE_TOML_PATH = "/usr/share/template/app.toml.template"

  def cmd_create_app(args)
    if args.empty?
      @history << "Usage: create_app <name>"
      @history << "  Generates /app/usr/<name>/<name>.app.{rb,toml} from template"
      return
    end

    name = args[0]
    unless valid_app_name?(name)
      @history << "Error: name must be lowercase letters/digits/underscore,"
      @history << "       starting with a letter (e.g. hello, my_clock)"
      return
    end

    dir = "/app/usr/#{name}"
    # The last two: an app of that name without a folder of its own.
    taken = [dir, "#{dir}.app.rb", "#{dir}.app.toml"]
    i = 0
    while i < taken.size
      if virtual_is_dir?(taken[i]) || virtual_file_exists?(taken[i])
        @history << "Error: #{taken[i]} already exists"
        return
      end
      i += 1
    end

    rb_tmpl   = read_template(TEMPLATE_RB_PATH)
    toml_tmpl = read_template(TEMPLATE_TOML_PATH)
    return if rb_tmpl.nil? || toml_tmpl.nil?

    class_name = to_class_name(name)
    title      = to_title_case(name)

    rb_content   = substitute_template(rb_tmpl, name, class_name, title)
    toml_content = substitute_template(toml_tmpl, name, class_name, title)

    return unless make_app_dir("/app/usr") && make_app_dir(dir)

    rb_virtual   = "#{dir}/#{name}.app.rb"
    toml_virtual = "#{dir}/#{name}.app.toml"
    unless write_text_file(rb_virtual, rb_content) && write_text_file(toml_virtual, toml_content)
      # Not half an app: all there is in the new folder is from here.
      begin
        File.delete(rb_virtual) if virtual_file_exists?(rb_virtual)
        File.delete(toml_virtual) if virtual_file_exists?(toml_virtual)
        Dir.delete(dir)
      rescue => e
        @history << "Error: cannot remove #{dir}: #{e.message}"
      end
      return
    end

    @history << "Created: #{rb_virtual}"
    @history << "Created: #{toml_virtual}"
    @history << "Tip: edit it with `edit #{rb_virtual}`"
  end

  def valid_app_name?(name)
    return false if name.nil? || name.length == 0
    first = name[0]
    return false unless first >= 'a' && first <= 'z'
    i = 0
    while i < name.length
      c = name[i]
      ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'
      return false unless ok
      i += 1
    end
    true
  end

  def to_class_name(snake)
    parts = snake.split('_')
    result = ""
    parts.each do |p|
      next if p.length == 0
      result += p[0].upcase + (p.length > 1 ? p[1..-1] : "")
    end
    result + "App"
  end

  def to_title_case(snake)
    parts = snake.split('_')
    out = []
    parts.each do |p|
      next if p.length == 0
      out << p[0].upcase + (p.length > 1 ? p[1..-1] : "")
    end
    out.join(' ')
  end

  def make_app_dir(dir)
    return true if virtual_is_dir?(dir)
    begin
      Dir.mkdir(dir)
      return true
    rescue => e
      @history << "Error: cannot create #{dir}: #{e.message}"
      return false
    end
  end

  def read_template(virtual_path)
    begin
      f = File.open(virtual_path, "r")
      content = f.read
      f.close
      return content
    rescue => e
      @history << "Error: cannot read template #{virtual_path}: #{e.message}"
      return nil
    end
  end

  def substitute_template(template, name, class_name, title)
    out = template
    out = out.gsub("{{name}}", name)
    out = out.gsub("{{class}}", class_name)
    out = out.gsub("{{title}}", title)
    out
  end

  def write_text_file(virtual_path, content)
    f = nil
    begin
      f = File.open(virtual_path, "w")
      f.write(content)
      f.close
      return true
    rescue => e
      @history << "Error: cannot write #{virtual_path}: #{e.message}"
      begin
        f.close if f
      rescue
        # Closed already, or the close is what failed.
      end
      return false
    end
  end
end
