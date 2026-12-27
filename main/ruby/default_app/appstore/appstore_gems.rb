# The App Store's side of Ruby gems (doc/rack_server N4): their rows, what is
# written about the selected one, Install and Remove. The installing itself
# is FmrbGems / FmrbGemInstall (common/fmrb_gems.rb), which the shell's gem
# command uses too.
#
# An app may name the gems it uses (the A line's last field, app_gems in
# its .app.toml; doc/rack_server N8): installing or updating it puts in the
# missing ones and what they need first, to the SD card when one is in
# (else this machine's storage, when it has room), after a confirm that
# names them and their sizes. When they cannot go in, neither does the app.
# They go where the app goes (doc/rack_server N9b): an app put in this
# machine's storage has its gems there too, and a gem that is only on the
# card does not count as installed for it.
# Removing the app leaves them (other apps may use them).
#
# Find lists the lists' gems after the apps; Installed lists the gems on this
# machine, one row each place they are in (with the list's row when a list
# has that version), so a gem no list names any more can still be removed.
module AppStoreGemsMixin
  def gem_row?(a)
    !a.nil? && a["kind"] == "gem"
  end

  def gems_installed
    @gem_inst ||= FmrbGems.installed
  end

  def gem_row_count
    @face == :find ? @list.gem_count : gems_installed.size
  end

  def gem_row_at(i)
    return @list.gem(i) if @face == :find
    g = gems_installed[i]
    entry = nil
    named = @list.named(g["name"])
    j = 0
    while j < named.size
      entry ||= named[j] if named[j]["version"] == g["version"]
      j += 1
    end
    { "kind" => "gem", "name" => g["name"], "version" => g["version"], "root" => g["root"],
      "entry" => entry, "needs" => entry ? entry["needs"] : [],
      "licenses" => entry ? entry["licenses"] : "" }
  end

  # The list's row of a (itself on Find, the matching one on Installed)
  def gem_entry(a)
    a["root"] ? a["entry"] : a
  end

  # "=" installed at this version, "^" an older one is installed
  def gem_mark(a)
    return "=" if a["root"]
    have = FmrbGems.installed_version(a["name"], gems_installed)
    return " " unless have
    FmrbGems.version_cmp(have, a["version"]) >= 0 ? "=" : "^"
  end

  def gem_label(a)
    mark = a["root"] ? " [gem, #{FmrbGems.where(a['root'])}]" : " [gem]"
    from = a["root"] ? "" : source_name(a["src"])
    mark = mark + " @" + from unless from.empty?
    head = "#{a['name']} v#{a['version']}"
    room = row_cols * 6 - FmrbI18n.text_width(mark)
    room = 24 if room < 24
    fit_text(fit_text(head, room) + mark, row_cols * 6)
  end

  def draw_gem_detail(a, x, y, w, cols)
    e = gem_entry(a)
    have = FmrbGems.installed_version(a["name"], gems_installed)
    head = "v#{a['version']} gem"
    head = "#{head} #{a['licenses']}" unless a["licenses"].to_s.empty?
    head = "#{head} (#{tr("have #{have}", "今は #{have}")})" if have && !a["root"]
    head = tr("#{head} in #{FmrbGems.where(a['root'])}", "#{head} (#{FmrbGems.where(a['root'])})") if a["root"]
    line = ""
    if a["root"]
      # Installed: what it needs (Remove takes this copy out)
      needs = FmrbGems.needs_of("#{a['root']}/#{a['name']}-#{a['version']}")
      line = if needs.empty?
               tr("needs no other gem", "ほかの gem は要りません")
             else
               tr("needs #{needs.join(', ')}", "必要な gem: #{needs.join(', ')}")
             end
    elsif e
      plan = gem_plan(e)
      if plan.is_a?(String)
        line = plan
      else
        adds = []
        i = 0
        while i < plan.size - 1
          adds << plan[i]["name"].to_s
          i += 1
        end
        line = adds.empty? ? "" : tr("also installs #{adds.join(', ')}. ", "#{adds.join(', ')} も入れます。")
        line += tr("Install puts it in #{place_name(@gem_to)}.", "#{place_name(@gem_to)}に入ります。")
      end
    else
      line = tr("no list has this version", "このバージョンはどの一覧にもありません")
    end
    put_text(x + 2, y, fit_text(head, cols * 6), theme_fg)
    first, second = wrap_text(line, w - 4)
    put_text(x + 2, y + 10, first, theme_fg)
    put_text(x + 2, y + 20, second, theme_fg)
  end

  # The plan for e to the place chosen, kept while e stays selected (each
  # look at what is installed reads directories)
  def gem_plan(e)
    key = "#{e['at']} #{@gem_to}"
    return @gem_plan if @gem_plan && @gem_plan_key == key
    @gem_plan_key = key
    @gem_plan = FmrbGems.plan(@list, e["name"], FmrbGems.root_of(@gem_to), e)
  end

  def gems_changed
    @gem_inst = nil
    @gem_plan = nil
    @gem_plan_key = nil
    @row = nil
  end

  def start_gem_install(a)
    if @gem_job || @job
      @note = busy_text
      return
    end
    e = gem_entry(a)
    unless e
      @note = tr("no list has #{a['name']} #{a['version']}", "#{a['name']} #{a['version']} はどの一覧にもありません")
      return
    end
    root = FmrbGems.root_of(@gem_to)
    gems_changed
    plan = FmrbGems.plan(@list, e["name"], root, e)
    if plan.is_a?(String)
      @note = plan
      return
    end
    why = FmrbGems.install_problem(plan, root)
    if why
      @note = not_installed_text(why)
      return
    end
    @gem_job = FmrbGemInstall.new(plan, root)
    @note = tr("getting #{e['name']}...", "取得中 #{e['name']}...")
  end

  def step_gem_install
    job = @gem_job
    before = job.progress
    job.step(60)
    msgs = job.messages
    if job.done?
      gems_changed
      @note = if job.ok?
                secs = "#{job.ms / 1000}.#{job.ms % 1000 / 100}"
                tr("installed #{gems_text(job.entries.size)} to #{FmrbGems.where(job.root)} in #{secs} s.",
                   "gem #{job.entries.size} 個を#{FmrbGems.where(job.root)}に入れました (#{secs} 秒)。")
              else
                not_installed_text(job.failed)
              end
      Log.info("appstore: gems: #{@note} (#{job.files_done} files, #{job.bytes_done} bytes, #{job.ms} ms)")
      @gem_job = nil
      gems_then_apps(job)
      refresh
      return
    end
    return if msgs.empty? && before == job.progress
    note = tr("getting #{job.progress}", "取得中 #{job.progress}")
    return if note == @note
    @note = note
    draw_progress
  end

  def remove_gem(a)
    root = a["root"]
    inst = gems_installed
    left = 0
    found = false
    i = 0
    while i < inst.size
      if inst[i]["name"] == a["name"]
        found = true if root.nil? || inst[i]["root"] == root
        left += 1 if root && inst[i]["root"] != root
      end
      i += 1
    end
    unless found
      @note = tr("it is not installed", "インストールされていません")
      return
    end
    users = left == 0 ? FmrbGems.users(a["name"], inst) : []
    if users.empty?
      remove_gem_files(a)
    else
      open_confirm(a, users)
    end
  end

  # The confirm's three lines for a gem other gems need
  def gem_question_lines(name, users)
    n = users.size
    if ja?
      used = n == 1 ? "これを使う gem が入っています:" : "これを使う gem が #{n} 個入っています:"
      return ["#{name} を削除しますか?", used, users.join(", ")]
    end
    ["Remove #{name}?", n == 1 ? "Installed gem using it:" : "#{n} installed gems use it:", users.join(", ")]
  end

  def remove_gem_files(a)
    begin
      gone = FmrbGems.remove(a["name"], a["root"])
      n = gone.size
      @note = tr("removed #{a['name']}#{n > 1 ? " (#{n} copies)" : ''}.",
                 "#{a['name']} を削除しました#{n > 1 ? " (#{n} か所)" : ''}。")
    rescue => e
      @note = not_all_removed_text(e)
    end
    gems_changed
  end

  # ---- the gems an app uses (app_gems) ------------------------------------

  # The gems the apps of plan name, in order, each once
  def app_gem_names(plan)
    names = []
    i = 0
    while i < plan.size
      g = plan[i]["gems"]
      i += 1
      next unless g.is_a?(Array)
      j = 0
      while j < g.size
        names << g[j] unless g[j].to_s.empty? || names.include?(g[j])
        j += 1
      end
    end
    names
  end

  # Why a cannot be installed here for its gems: this machine cannot load
  # them (Retro), or nil
  def gems_blocked(a)
    g = a["gems"]
    return nil unless g.is_a?(Array) && !g.empty? && !@gems_ok
    tr("needs Ruby gems (#{g.join(', ')}), which load on Modern and the browser only",
       "Ruby gem (#{g.join(', ')}) が必要です。gem が動くのは Modern とブラウザ版だけです")
  end

  # Before the apps of plan (the app last) go in: the gems they use that are
  # missing. true when this took the install over (the confirm is open, or
  # the note says why nothing is installed); false to install the apps as
  # before (they name no gem, or all of them are there).
  def gems_first(plan)
    @with_gems = nil
    names = app_gem_names(plan)
    return false if names.empty?
    if @gem_job
      @note = busy_text
      return true
    end
    app_to = target_root(plan.last) == AppStoreApp::SD_INSTALL_ROOT ? "sd" : "internal"
    root = FmrbGems.root_of(FmrbGems.default_to(app_to))
    gems_changed
    entries = FmrbGems.plan_names(@list, names, plan.last["src"], root)
    if entries.is_a?(String)
      @note = not_installed_text(entries)
      return true
    end
    return false if entries.empty?
    why = FmrbGems.install_problem(entries, root)
    if why
      @note = not_installed_text("#{tr('gems', 'gem')}: #{why}")
      return true
    end
    sizes = []
    i = 0
    while i < entries.size
      sizes << FmrbGems.fetch_bytes(entries[i], root)
      i += 1
    end
    open_confirm(plan.last, [], { app: plan.last, users: [], gems: entries, sizes: sizes, plan: plan, root: root })
    true
  end

  def kb_text(n)
    return "#{n}B" if n < 1024
    return "#{(n + 1023) / 1024}K" if n < 1048576
    "#{n / 1048576}.#{n % 1048576 * 10 / 1048576}M"
  end

  # The confirm's lines for an app with gems to put in: the question, the
  # total and where, and each gem with its size, as many a line as fit in
  # cols characters
  def gems_question_lines(c, cols)
    e = c[:gems]
    total = 0
    i = 0
    while i < c[:sizes].size
      total += c[:sizes][i]
      i += 1
    end
    sd = c[:root] == FmrbGems::SD_ROOT
    n = e.size
    lines = if ja?
              ["#{plain_name(c[:app])} と gem #{n} 個を入れますか?",
               "gem は合わせて #{kb_text(total)}、#{sd ? 'SD カード' : '本体'}に入ります:"]
            else
              ["Install #{c[:app]['name']} with #{gems_text(n)}?",
               "#{kb_text(total)} of gems to #{sd ? 'the SD card' : 'this machine'}:"]
            end
    line = ""
    i = 0
    while i < n
      item = "#{e[i]['name']} #{kb_text(c[:sizes][i])}"
      item += "," if i < n - 1
      if !line.empty? && line.length + 1 + item.length > cols
        lines << line
        line = item
      else
        line = line.empty? ? item : "#{line} #{item}"
      end
      i += 1
    end
    lines << line unless line.empty?
    lines
  end

  # The confirm for gems: wider than the removal's, and as tall as its lines
  # (cut where the window ends)
  def gems_confirm_box
    w = area_w - 16
    w = 400 if w > 400
    lines = gems_question_lines(@confirm, (w - 8) / 6)
    room = (area_h - list_y - 4 - 17 - AppStoreApp::BAR_H - 8) / 10
    room = 3 if room < 3
    n = lines.size > room ? room : lines.size
    @confirm[:rows] = n
    [(area_w - w) / 2, list_y + 2, w, 17 + n * 10 + AppStoreApp::BAR_H + 8]
  end

  def draw_gems_confirm(x, y, cols)
    lines = gems_question_lines(@confirm, cols)
    n = @confirm[:rows] || lines.size
    i = 0
    while i < n && i < lines.size
      t = lines[i]
      t = "#{t[0, cols - 3]}..." if i == n - 1 && lines.size > n
      put_text(x + 4, y + 17 + i * 10, fit_text(t, cols * 6), theme_fg)
      i += 1
    end
  end

  # Yes: the gems first (FmrbGemInstall), then the apps (step_gem_install
  # hands them on); No: nothing
  def close_gems_confirm(c, yes)
    unless yes
      @note = tr("not installed", "インストールしませんでした")
      return
    end
    @gem_job = FmrbGemInstall.new(c[:gems], c[:root])
    @after_gems = c[:plan]
    @note = tr("getting the gems of #{c[:app]['name']}...", "#{plain_name(c[:app])} の gem を取得中...")
  end

  # The gems of an app are in (or failed): its apps go on, or nothing does
  def gems_then_apps(job)
    plan = @after_gems
    @after_gems = nil
    return unless plan
    unless job.ok?
      @note = not_installed_text(job.failed)
      return
    end
    @with_gems = job.entries.size
    @queue = plan
    @installed = []
    next_job
  end

  def gems_text(n)
    "#{n} gem#{n == 1 ? '' : 's'}"
  end

  # What the notes of apps and gems share
  def busy_text
    tr("an install is running", "ほかのインストールの途中です")
  end

  def not_installed_text(why)
    tr("not installed: #{why}", "インストールできません: #{why}")
  end

  def not_all_removed_text(e)
    tr("could not remove all of it: #{e.message}", "全部は削除できませんでした: #{e.message}")
  end

  def place_name(place)
    place == "sd" ? tr("the SD card", "SD カード") : tr("this machine's storage", "本体")
  end
end
