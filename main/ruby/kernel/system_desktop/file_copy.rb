# File Manager paste: a file, or a folder with everything in it, copied a
# little at every update of the desktop.
#
# A folder can be long (an app with its pictures) and the flash is slow, so
# the copy is a list of what is still to do, worked off for FCOPY_SLICE_US at
# a time (tick_file_copy, from on_update): input and the pointer go on
# meanwhile. The File Manager may be closed or show another folder while it
# runs; the header says how far it is ("[Copying 12]").
#
# What is already there keeps to the rule of a single file: a file of the
# same name is replaced, a folder of the same name is added to.

module FileCopyMixin
  FCOPY_CHUNK = 4096
  FCOPY_SLICE_US = 30_000
  # Folders inside folders. A link to a folder above it (the PC's own files
  # under /mnt) would never end; nothing real is this deep.
  FCOPY_MAX_DEPTH = 16
  FCOPY_DRAW_MS = 1000

  # Start copying src (a file or a folder) to dst, its full new path. The
  # caller has checked that dst is neither src nor inside it.
  def file_copy_start(src, dst)
    @fcopy_src = [src]
    @fcopy_dst = [dst]
    @fcopy_depth = [0]
    @fcopy_name = src
    @fcopy_done = 0
    @fcopy_in = nil
    @fcopy_out = nil
    @fcopy_drawn = Machine.board_millis
    @fcopy_active = true
    nil
  end

  # One slice of the copy. false when there is none to do.
  def tick_file_copy
    return false unless @fcopy_active
    t0 = Machine.uptime_us
    while @fcopy_active && Machine.uptime_us - t0 < FCOPY_SLICE_US
      file_copy_step
    end
    if @fcopy_active && @file_manager_open && Machine.board_millis - @fcopy_drawn >= FCOPY_DRAW_MS
      @fcopy_drawn = Machine.board_millis
      draw_foreground
    end
    true
  end

  # One chunk of the open file, or the next entry of the list.
  def file_copy_step
    if @fcopy_in
      file_copy_chunk
    elsif @fcopy_src.size == 0
      Log.info("File manager: pasted #{@fcopy_name} (#{@fcopy_done} files)")
      file_copy_finish(nil)
    else
      src = @fcopy_src.pop.to_s
      dst = @fcopy_dst.pop.to_s
      depth = @fcopy_depth.pop.to_i
      if File.directory?(src)
        file_copy_enter(src, dst, depth)
      else
        file_copy_open(src, dst)
      end
    end
    nil
  rescue => e
    Log.error("File manager: paste failed: #{e.message}")
    file_copy_finish(@fcopy_at)
    nil
  end

  # A folder: made at the other end, and its entries put on the list.
  def file_copy_enter(src, dst, depth)
    @fcopy_at = src
    if depth >= FCOPY_MAX_DEPTH
      Log.error("File manager: #{src} is more than #{FCOPY_MAX_DEPTH} folders deep")
      file_copy_finish(src)
      return nil
    end
    Dir.mkdir(dst) unless File.directory?(dst)
    dir = Dir.open(src)
    while (ent = dir.read)
      next if ent == "." || ent == ".."
      @fcopy_src << "#{src}/#{ent}"
      @fcopy_dst << "#{dst}/#{ent}"
      @fcopy_depth << depth + 1
    end
    dir.close
    nil
  end

  def file_copy_open(src, dst)
    @fcopy_at = src
    @fcopy_bytes = 0
    @fcopy_to = ""
    # A folder has the name: the open below would fail on some file systems
    # only.
    if File.directory?(dst)
      Log.error("File manager: #{dst} is a folder")
      file_copy_finish(src)
      return nil
    end
    @fcopy_in = File.open(src, "r")
    @fcopy_out = File.open(dst, "w")
    @fcopy_to = dst
    nil
  end

  def file_copy_chunk
    data = @fcopy_in.read(FCOPY_CHUNK)
    if data && data.bytesize > 0
      @fcopy_out.write(data)
      @fcopy_bytes += data.bytesize
      return nil
    end
    file_copy_close
    # A full disk may only show in what arrived.
    got = File.size(@fcopy_to)
    if got != @fcopy_bytes
      Log.error("File manager: #{@fcopy_to}: #{got} of #{@fcopy_bytes} bytes written")
      file_copy_finish(@fcopy_at)
      return nil
    end
    @fcopy_to = ""
    @fcopy_done += 1
    nil
  end

  def file_copy_close
    fin = @fcopy_in
    fout = @fcopy_out
    @fcopy_in = nil
    @fcopy_out = nil
    fin.close if fin
    fout.close if fout
    nil
  end

  # The end of the copy: failed names what could not be copied, nil when all
  # of it was. What was copied before a failure stays; half a file does not.
  def file_copy_finish(failed)
    @fcopy_active = false
    @fcopy_src = []
    @fcopy_dst = []
    @fcopy_depth = []
    file_copy_abandon if failed
    if @file_manager_open
      file_copy_rescan
      draw_foreground
    end
    fmgr_notice("Could not copy #{failed}.\n#{@fcopy_done} files were copied.") if failed
    nil
  end

  def file_copy_abandon
    file_copy_close
    File.delete(@fcopy_to) if @fcopy_to != ""
    @fcopy_to = ""
    nil
  rescue => e
    Log.warn("File manager: #{@fcopy_to}: #{e.message}")
    @fcopy_to = ""
    nil
  end

  # Read the shown folder again, with the selection and the scroll where the
  # user has them: they may have moved on while the copy ran.
  def file_copy_rescan
    name = ""
    ent = fmgr_selected_entry
    name = ent[:name].to_s if ent
    top = @file_manager_scroll
    scan_file_manager_dir
    @file_manager_scroll = top if top < @file_manager_entries.size
    i = 0
    while i < @file_manager_entries.size
      @file_manager_selected = i if name != "" && @file_manager_entries[i][:name] == name
      i += 1
    end
    nil
  end
end
