# Installing and removing apps: where an app is and where it goes (this
# machine's storage or the SD card), the queue of an install, the launcher.
#
# A part of AppStoreApp (appstore.app.rb), read before it.
class AppStoreApp < FmrbApp
  # ---- what is on this machine -------------------------------------------

  # The installed app's directory, in root (where an install puts it) or
  # where it is installed (this machine's storage first, then the card)
  def app_dir(id, root = nil)
    "#{root || installed_root(id) || INSTALL_ROOT}/#{id}"
  end

  # The place id is installed in (INSTALL_ROOT or SD_INSTALL_ROOT), or nil
  def installed_root(id)
    return INSTALL_ROOT if Dir.exist?("#{INSTALL_ROOT}/#{id}")
    return SD_INSTALL_ROOT if @card && Dir.exist?("#{SD_INSTALL_ROOT}/#{id}")
    nil
  end

  # Where an install of a puts it: where it is, when it is installed (an
  # update stays there); else the card when that is chosen and the list
  # marks the app sd_ok; else this machine's storage.
  def target_root(a)
    root = installed_root(a["id"].to_s)
    return root if root
    return SD_INSTALL_ROOT if @app_to == "sd" && @card && sd_ok?(a)
    INSTALL_ROOT
  end

  # The list says the app finds its files wherever it is (no /app/usr in
  # its code: family-mruby-apps' validate)
  def sd_ok?(a)
    a["sd_ok"] == "1"
  end

  # The place choice is for the selected app: one not installed yet that
  # may go to the card, when a card is in
  def app_to_choice?(a)
    return false unless @card && a && !gem_row?(a)
    sd_ok?(a) && installed_version(a["id"].to_s).nil?
  end

  # The "Remove SD" button: for an app that is on the
  # card as well as in this machine's storage
  def sd_del_choice?(a)
    return false unless a && !gem_row?(a)
    sd_twin?(a["id"].to_s)
  end

  # The place apps (gem false) or gems go, from the choice under the
  # details: "sd" or "internal"
  def set_place(gem, place)
    return if (gem ? @gem_to : @app_to) == place
    gem ? (@gem_to = place) : (@app_to = place)
    where = place_name(place)
    @note = tr("#{gem ? 'gems' : 'apps'} go to #{where}", "#{gem ? 'gem ' : 'アプリ'}は#{where}に入れます")
  end

  # The installed .app.toml is the record: app_id and app_version are in it,
  # so there is no separate ledger to keep in step with the files.
  def installed_version(id)
    info = installed_info(id)
    info ? info[0] : nil
  end

  # [version, the URL of the list it came from, also on the card], or nil
  # when not installed. Kept until an install or a removal changes it: every
  # row asks.
  def installed_info(id)
    v = @inst[id]
    return (v ? v : nil) unless v.nil?
    # A long list scrolled through asks for every id of it
    @inst = {} if @inst.size >= 64
    path = "#{app_dir(id)}/#{id}.app.toml"
    info = false
    if File.exist?(path)
      text = File.read(path)
      info = if text
               [value_of(text, "app_version") || "?", value_of(text, SOURCE_KEY) || base]
             else
               ["?", base]
             end
      info << sd_twin_here?(id)
    end
    @inst["" + id] = info # a copy: id may be a slice of its whole line
    info ? info : nil
  end

  # An install or a removal changed what is here
  def forget_installed
    @inst = {}
    view_changed
  end

  # The same id on the card as well as in this machine's storage: the one in
  # this machine's storage is the one shown and run (the launcher's rule too),
  # and the card's stays hidden until it is removed (Remove SD) or the other
  # one is. That happens when an app is installed while the card is out.
  def sd_twin?(id)
    info = installed_info(id)
    info ? info[2] == true : false
  end

  def sd_twin_here?(id)
    @card && installed_root(id) == INSTALL_ROOT && Dir.exist?("#{SD_INSTALL_ROOT}/#{id}") ? true : false
  end

  # One top-level key of a .app.toml, as text (nil without it, or when the
  # file is not TOML). Read through FmrbToml, the reader the spawner uses.
  def value_of(text, key)
    conf = FmrbToml.parse(text)
    v = conf ? conf[key] : nil
    v.nil? ? nil : v.to_s
  end

  # ---- installing ---------------------------------------------------------

  def start_install(a)
    if @gem_job
      @note = busy_text
      return
    end
    why = blocked_reason(a)
    if why
      @note = why
      return
    end
    plan = install_plan(a)
    if plan.is_a?(String)
      @note = plan
      return
    end
    plan << a
    # Every app's files are checked before anything is fetched, so a list
    # that lacks them stops here rather than after a dependency went in.
    i = 0
    while i < plan.size
      bad = check_files(plan[i])
      if plan[i]["file_n"] == 0
        @note = FmrbGems.no_files_text(plain_name(plan[i]))
        return
      end
      if bad
        @note = FmrbGems.outside_text(bad, plain_name(plan[i]))
        return
      end
      i += 1
    end
    # The card chosen, and apps going in that are not marked for it: they go
    # to this machine's storage, after a confirm that says so.
    not_sd = not_for_sd(plan)
    unless not_sd.empty?
      open_confirm(a, [], { app: a, users: [], not_sd: not_sd, plan: plan })
      return
    end
    install_checked(plan)
  end

  # Goes through the files of a, leaving how many there are in a["file_n"]:
  # the first path that would land outside the app's directory, or nil. The
  # list is read a line at a time here and in the install, so an app of many
  # files takes no more than one of few.
  def check_files(a)
    n = 0
    bad = nil
    pos = a["list"].body_at(a["at"])
    while (r = a["list"].next_line(70, pos)) # F
      pos = r[1]
      n += 1
      bad ||= unsafe_path(r[0][1].to_s)
    end
    a["file_n"] = n
    bad
  end

  # The names of the apps of plan not installed yet that would go to the
  # card but are not marked sd_ok (empty when the card is not chosen)
  def not_for_sd(plan)
    out = []
    return out unless @app_to == "sd" && @card
    i = 0
    while i < plan.size
      p = plan[i]
      i += 1
      next if installed_root(p["id"].to_s) || sd_ok?(p)
      out << plain_name(p)
    end
    out
  end

  def install_checked(plan)
    # The gems the apps use, when some are missing: a confirm, and the apps
    # after them (appstore_gems.rb)
    return if gems_first(plan)
    @queue = plan
    @installed = []
    next_job
  end

  # The next app of the queue. One at a time, each fetched, checked and
  # written whole before the next starts: a dependency that went in stays
  # in even when the app after it fails, since it is a complete app of its
  # own, and installing again then only fetches what is still missing.
  def next_job
    a = @queue.shift
    return false unless a
    n = a["file_n"]
    @job = { app: a, count: n, idx: 0, pos: a["list"].body_at(a["at"]), file: nil, req: nil, digest: new_digest,
             large: large_memory_needed?(a), root: target_root(a),
             label: @queue.empty? && @installed.empty? ? "" : "#{plain_name(a)} " }
    @note = getting_text(@job)
    begin
      open_stage(a["id"].to_s, @job[:root])
    rescue => e
      fail_job(tr("cannot write in #{@job[:root]}: #{e.message}", "#{@job[:root]} に書き込めません: #{e.message}"))
    end
    true
  end

  def getting_text(job)
    what = "#{job[:label]}#{job[:idx] + 1}/#{job[:count]}..."
    tr("getting #{what}", "取得中 #{what}")
  end

  # An install that went wrong: the apps after it in the queue are not
  # tried (the app itself is always the last one), and what it had written
  # so far goes.
  def fail_job(note)
    label = @job ? @job[:label].to_s : ""
    if @job
      begin
        remove_tree(stage_dir(@job[:app]["id"].to_s, @job[:root]))
      rescue => e
        Log.warn("appstore: could not clear the staging directory: #{e.message}")
      end
    end
    @note = "#{label}#{note}"
    @job = nil
    @queue = []
  end

  def finish_install(job)
    a = job[:app]
    id = a["id"].to_s
    large = job[:large]
    begin
      swap_in(id, job[:root])
    rescue => e
      fail_job(tr("cannot put #{id} in place (#{e.message})", "#{id} を置き換えられません (#{e.message})"))
      return
    end
    drop_launcher_cache
    forget_installed
    @job = nil
    @installed << a
    return if next_job
    names = []
    i = 0
    while i < @installed.size - 1
      names << plain_name(@installed[i])
      i += 1
    end
    gems = @with_gems
    @with_gems = nil
    @note = ja? ? installed_ja(names, gems, large, job[:unchecked]) : installed_en(names, gems, large, job[:unchecked])
    tell_launcher(id)
  end

  # What went in with the app (names: apps, gems: how many or nil), and what
  # is worth knowing about it
  def installed_en(names, gems, large, unchecked)
    with = names.empty? ? "" : " with #{names.join(', ')}"
    with = with.empty? ? " with #{gems_text(gems)}" : "#{with} and #{gems_text(gems)}" if gems
    "installed#{with}#{unchecked ? ' (size checked only)' : ''}#{large ? ', large pool' : ''}."
  end

  def installed_ja(names, gems, large, unchecked)
    also = names.join(", ")
    also = also.empty? ? "gem #{gems} 個" : "#{also} と gem #{gems} 個" if gems
    note = also.empty? ? "インストールしました。" : "#{also} も一緒にインストールしました。"
    note += "大きいメモリで動きます。" if large
    note += "確認したのは大きさだけです。" if unchecked
    note
  end

  # The firmware's key is a boolean and means a different number on every
  # machine, so the size travels in the list and the boolean is written here,
  # for here.
  def large_memory_needed?(a)
    kb = heap_kb(a)
    !kb.nil? && kb > @info[:pool]
  end

  def with_large_memory(text)
    return text if value_of(text, "large_memory")
    "#{text}\n# Written when this app was installed: it wants more heap than\n" \
    "# this machine's ordinary pool holds.\nlarge_memory = 1\n"
  end

  # An app from a list other than the main one says which, so that updates
  # are looked for there. Written after the digest was taken, like
  # large_memory.
  def with_source(text, a)
    return text if main_source?(a)
    "#{text}\n# Written when this app was installed: the list it came from.\n" \
    "#{SOURCE_KEY} = \"#{a['src']}\"\n"
  end

  def remove_files(id)
    remove_tree(app_dir(id))
  end

  # A directory and everything in it, every level (nothing when it is not
  # there).
  def remove_tree(dir)
    return unless Dir.exist?(dir)
    names = Dir.children(dir)
    i = 0
    while i < names.size
      n = names[i]
      i += 1
      next if n == "." || n == ".."
      path = "#{dir}/#{n}"
      if Dir.exist?(path)
        remove_tree(path)
      else
        File.delete(path)
      end
    end
    Dir.rmdir(dir)
  end

  # Removing an app that installed apps still use asks first; nothing else
  # is removed with it either way (what it needs stays too).
  def remove_app(a)
    id = a["id"].to_s
    unless installed_version(id)
      @note = tr("it is not installed", "インストールされていません")
      return
    end
    users = dependents(id)
    if users.empty?
      remove_files_of(a)
    else
      open_confirm(a, users)
    end
  end

  def remove_files_of(a)
    twin = sd_twin?(a["id"].to_s)
    forget_installed
    begin
      remove_files(a["id"].to_s)
    rescue => e
      drop_launcher_cache
      tell_launcher(a["id"].to_s)
      @note = not_all_removed_text(e)
      return
    end
    drop_picture_copies(a["id"].to_s) unless twin
    drop_launcher_cache
    tell_launcher(a["id"].to_s)
    @note = tr("removed.", "削除しました。")
    @note += tr(" The copy on SD is the one now.", "これからは SD の方を使います。") if twin
  end

  # The copies of its pictures an app keeps on the display side, by the custom
  # /cache/app/<its id>. They are made again from the originals; what cannot
  # be removed only takes room.
  def drop_picture_copies(id)
    r = FmrbApp._clear_cache("/cache/app/#{id}")
    Log.info("appstore: #{id}: #{r[:deleted]} picture copies removed") if r[:ok]
    # The folder itself, where the display side's storage is this machine's.
    Dir.rmdir("/cache/app/#{id}") if Dir.exist?("/cache/app/#{id}")
  rescue => e
    Log.warn("appstore: could not remove the picture copies of #{id}: #{e.message}")
  end

  # Remove SD: the card's copy of an app that is in this machine's storage
  # too (sd_twin?). Nothing uses that copy while the other is there, so it
  # asks without the dependents.
  def remove_sd_copy(a)
    return unless a && sd_twin?(a["id"].to_s)
    open_confirm(a, [], { app: a, users: [], sd_copy: true })
  end

  def remove_sd_copy_files(a)
    id = a["id"].to_s
    forget_installed
    @note = tr("removed the copy on SD.", "SD の方を削除しました。")
    begin
      remove_tree("#{SD_INSTALL_ROOT}/#{id}")
    rescue => e
      @note = tr("could not remove all of the copy on SD: #{e.message}", "SD の方を全部は削除できませんでした: #{e.message}")
    end
    drop_launcher_cache
    tell_launcher(id)
  end

  # Boot trusts this file without revalidating it, so an app that was just
  # added is invisible until it is gone (launcher_scan.rb). The browser never has
  # one -- it is not among the directories that survive a reload -- so this
  # quietly does nothing there.
  # The launcher reads /app once more: the kernel passes "apps_installed" on
  # to the desktop, which rescans now when the launcher is open, else when
  # it opens next (the transfer app's install uses the same note). Sent once
  # at the end of an install queue, not per app.
  def tell_launcher(name)
    send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL,
                 { "cmd" => "apps_installed", "name" => name })
  rescue => e
    Log.warn("appstore: could not tell the launcher: #{e.message}")
  end

  def drop_launcher_cache
    File.delete(CACHE_PATH) if File.exist?(CACHE_PATH)
  rescue => e
    Log.warn("appstore: could not drop the launcher cache: #{e.message}")
  end

end
