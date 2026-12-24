# An install's files on their way in: the staging directory, the checks of
# ids, paths and the digest, and fetching the files one by one.
#
# A part of AppStoreApp (appstore.app.rb), read before it.
class AppStoreApp < FmrbApp
  # ---- the staging directory ------------------------------------------------
  #
  # /app/usr/.<id>.part/ gathers the files of an install; /app/usr/.<id>.old/
  # holds the installed app for the moment the two change places. The
  # launcher walks only names without a dot, so it sees neither. An app id
  # is [a-z0-9_], so these names cannot be an app's, nor the transfer app's
  # (.<name>.new/ and .<name>.app.part).

  # Both beside the app, in the place it goes (root): a rename does not
  # cross from the card to this machine's storage.
  def stage_dir(id, root)
    "#{root}/.#{id}.part"
  end

  def retired_dir(id, root)
    "#{root}/.#{id}.old"
  end

  def open_stage(id, root)
    mkdir_p(root)
    stage = stage_dir(id, root)
    remove_tree(stage)
    Dir.mkdir(stage)
  end

  # One fetched file into the staging directory, making the directories on
  # its way.
  def write_staged(job, name, data)
    path = stage_dir(job[:app]["id"].to_s, job[:root])
    parts = name.split("/")
    i = 0
    while i < parts.size - 1
      path = "#{path}/#{parts[i]}"
      Dir.mkdir(path) unless Dir.exist?(path)
      i += 1
    end
    data = with_large_memory(data) if job[:large] && name.end_with?(".app.toml")
    data = with_source(data, job[:app]) if name == "#{job[:app]['id']}.app.toml"
    File.write("#{path}/#{parts[parts.size - 1]}", data)
  end

  # The complete staging directory takes the installed app's place. The
  # installed one steps aside first and is put back if the staging directory
  # cannot move in, so at every point one whole app is in /app/usr/<id>.
  def swap_in(id, root)
    dir = app_dir(id, root)
    stage = stage_dir(id, root)
    old = retired_dir(id, root)
    remove_tree(old)
    had = Dir.exist?(dir)
    File.rename(dir, old) if had
    begin
      File.rename(stage, dir)
    rescue => e
      File.rename(old, dir) if had
      raise e
    end
    begin
      remove_tree(old) if had
    rescue => e
      # the new app is in; what is left of the old one goes next time
      Log.warn("appstore: #{old}: #{e.message}")
    end
  end

  # What an install cut short left in /app/usr (the store closed half way,
  # the power gone). A staging directory is never a whole app that has been
  # checked, so it goes. A retired app whose place is empty is the installed
  # one, caught between the two renames of swap_in: it goes back.
  def sweep_leftovers
    sweep_leftovers_in(INSTALL_ROOT)
    sweep_leftovers_in(SD_INSTALL_ROOT) if @card
  end

  def sweep_leftovers_in(root)
    names = Dir.exist?(root) ? Dir.children(root) : []
    i = 0
    while i < names.size
      n = names[i]
      i += 1
      next unless n.start_with?(".")
      id = leftover_id(n, ".part")
      if id
        Log.info("appstore: #{n} left by an install that did not finish; removed")
        remove_tree("#{root}/#{n}")
        next
      end
      id = leftover_id(n, ".old")
      next unless id
      if Dir.exist?(app_dir(id, root))
        remove_tree("#{root}/#{n}")
      else
        Log.info("appstore: #{n} put back as #{id}")
        File.rename("#{root}/#{n}", app_dir(id, root))
      end
    end
  rescue => e
    Log.warn("appstore: cleaning #{root}: #{e.message}")
  end

  # A directory and the ones on its way
  def mkdir_p(path)
    cur = ""
    parts = path.split("/")
    i = 0
    while i < parts.size
      part = parts[i]
      i += 1
      next if part.empty?
      cur = "#{cur}/#{part}"
      Dir.mkdir(cur) unless Dir.exist?(cur)
    end
  end

  # ".<id><suffix>" -> id, or nil when n is not that shape.
  def leftover_id(n, suffix)
    return nil unless n.end_with?(suffix)
    len = n.bytesize - 1 - suffix.bytesize
    return nil if len < 1
    id = n.byteslice(1, len).to_s
    app_id?(id) ? id : nil
  end

  # [a-z0-9_], 1 to 31 characters (what the list's validate allows).
  def self.app_id?(id)
    n = id.bytesize
    return false if n < 1 || n > 31
    j = 0
    while j < n
      c = id.getbyte(j)
      return false unless (c >= 97 && c <= 122) || (c >= 48 && c <= 57) || c == 95
      j += 1
    end
    true
  end

  def app_id?(id)
    AppStoreApp.app_id?(id)
  end

  # p when it would land outside the app's directory (or has a part that is
  # empty, "." or ".."), or nil.
  def unsafe_path(p)
    return "an empty name" if p.empty?
    return p if p.start_with?("/") || p.end_with?("/")
    parts = p.split("/")
    j = 0
    while j < parts.size
      pc = parts[j]
      return p if pc.empty? || pc == "." || pc == ".."
      j += 1
    end
    nil
  end

  # One digest for the whole app, not one per file: the list carries a single
  # sha256 and this keeps a single running digest against it, whatever the
  # app grows to. Knowing which file differed would not help -- a mismatch
  # throws the install away whole.
  #
  # nil where there is no digest to be had (a build without mbedTLS; the
  # browser build has it since doc/rack_server N11b), and saying so is
  # better than pretending the check happened.
  def new_digest
    return nil unless Object.const_defined?(:MbedTLS)
    ::MbedTLS::Digest.new(:sha256)
  rescue => e
    Log.warn("appstore: no digest available: #{e.message}")
    nil
  end

  # Each file is framed by its own name and length before its bytes, so that
  # two different splits of the same stream cannot hash alike. tools/registry.rb
  # in family-mruby-apps builds it the same way, in the same order.
  def digest_file(d, name, body)
    return unless d
    d.update(name)
    d.update("\n")
    d.update(body.bytesize.to_s)
    d.update("\n")
    d.update(body)
  end

  def to_hex(bin)
    out = ""
    i = 0
    n = bin.bytesize
    while i < n
      b = bin.getbyte(i)
      out += HEX[b >> 4]
      out += HEX[b & 15]
      i += 1
    end
    out
  end

  # Driven from on_update. Each file goes into the staging directory as it
  # arrives, and only the whole, checked app is put in place, so a failure
  # halfway through cannot leave half an app behind.
  def step_install
    job = @job
    return unless job
    if job[:req].nil?
      r = job[:app]["list"].next_line(70, job[:pos]) # F
      if r.nil?
        fail_job("the list cannot be read back; Reload")
        return
      end
      job[:pos] = r[1]
      f = { "path" => r[0][1].to_s, "size" => r[0][2].to_i }
      job[:file] = f
      job[:req] = FmrbNet.request(job[:app]["src"].to_s + job[:app]["base"].to_s + f["path"].to_s)
      return
    end
    return unless job[:req].done?
    req = job[:req]
    f = job[:file]
    unless req.ok?
      fail_job("#{f['path']}: #{req.error || "status #{req.status}"}")
      return
    end
    body = req.body.to_s
    size = f["size"]
    # Size first: it is free, and a truncated transfer is worth catching
    # before the digest gets a chance to blame the whole app for it.
    if size.is_a?(Integer) && body.bytesize != size
      fail_job("#{f['path']}: #{body.bytesize}B, expected #{size}B")
      return
    end
    digest_file(job[:digest], f["path"].to_s, body)
    begin
      write_staged(job, f["path"].to_s, body)
    rescue => e
      fail_job("#{f['path']}: cannot write (#{e.message})")
      return
    end
    job[:req] = nil
    job[:idx] += 1
    if job[:idx] >= job[:count]
      return unless digest_ok?(job)
      finish_install(job)
    else
      @note = "getting #{job[:label]}#{job[:idx] + 1}/#{job[:count]}..."
    end
  end

  # true to go on, false when the install has already been abandoned.
  def digest_ok?(job)
    want = job[:app]["sha256"]
    d = job[:digest]
    if d.nil? || !want.is_a?(String)
      # No check was made, and the note says so rather than implying one was.
      job[:unchecked] = true
      return true
    end
    got = to_hex(d.finish)
    return true if got == want
    fail_job("the files do not match the list (#{got[0, 8]} vs #{want[0, 8]})")
    false
  end

end
