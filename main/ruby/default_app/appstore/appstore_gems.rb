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

  def add_gem_rows(list)
    if @face == :find
      i = 0
      while i < @gems.size
        list << @gems[i]
        i += 1
      end
      return
    end
    inst = gems_installed
    i = 0
    while i < inst.size
      g = inst[i]
      i += 1
      entry = nil
      j = 0
      while j < @gems.size
        e = @gems[j]
        j += 1
        if e["name"] == g["name"] && e["version"] == g["version"]
          entry = e
          break
        end
      end
      list << { "kind" => "gem", "name" => g["name"], "version" => g["version"], "root" => g["root"],
                "entry" => entry, "needs" => entry ? entry["needs"] : [],
                "licenses" => entry ? entry["licenses"] : "" }
    end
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
    room = row_cols - mark.length
    room = 4 if room < 4
    (head[0, room].to_s + mark)[0, row_cols].to_s
  end

  def gem_to_label
    @gem_to == "sd" ? "To SD" : "To int."
  end

  def turn_gem_to
    @gem_to = @gem_to == "sd" ? "internal" : "sd"
    @ui.set_text(:b_to, gem_to_label)
    @note = "gems go to #{@gem_to == 'sd' ? 'the SD card' : "this machine's storage"}"
  end

  # The Pictures button gives way to the place a gem goes, while a gem row is
  # selected (and a card is in); the place an app goes is after it, and so
  # is Remove SD
  def sync_gem_button
    lists = (@face == :sources)
    a = current
    gem = !lists && gem_row?(a)
    want = gem && @sd
    pic = !lists && pictures? && !gem
    app_to = !lists && !gem && app_to_choice?(a)
    sd_del = !lists && !gem && sd_del_choice?(a)
    return if @ui.find(:b_to).nil?
    return if @gem_btn == [want, pic, app_to, sd_del]
    @gem_btn = [want, pic, app_to, sd_del]
    @ui.set_visible(:b_pic, pic)
    @ui.set_visible(:b_to, want)
    @ui.set_visible(:b_app_to, app_to)
    @ui.set_visible(:b_sd_del, sd_del)
    @ui.flush
  end

  def draw_gem_detail(a, x, y, w, cols)
    e = gem_entry(a)
    have = FmrbGems.installed_version(a["name"], gems_installed)
    head = "v#{a['version']} gem"
    head = "#{head} #{a['licenses']}" unless a["licenses"].to_s.empty?
    head = "#{head} (have #{have})" if have && !a["root"]
    head = "#{head} in #{FmrbGems.where(a['root'])}" if a["root"]
    line = ""
    if a["root"]
      # Installed: what it needs (Remove takes this copy out)
      needs = FmrbGems.needs_of("#{a['root']}/#{a['name']}-#{a['version']}")
      line = needs.empty? ? "needs no other gem" : "needs #{needs.join(', ')}"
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
        line = adds.empty? ? "" : "also installs #{adds.join(', ')}. "
        line += "Install puts it in #{@gem_to == 'sd' ? 'the SD card' : "this machine's storage"}."
      end
    else
      line = "no list has this version"
    end
    @gfx.draw_text(x + 2, y, head[0, cols].to_s, theme_fg, theme_bg)
    first, second = wrap_text(line, w - 4)
    @gfx.draw_text(x + 2, y + 10, first, theme_fg, theme_bg)
    @gfx.draw_text(x + 2, y + 20, second, theme_fg, theme_bg)
  end

  # The plan for e to the place chosen, kept while e stays selected (each
  # look at what is installed reads directories)
  def gem_plan(e)
    return @gem_plan if @gem_plan_key && @gem_plan_key[0].equal?(e) && @gem_plan_key[1] == @gem_to && @gem_plan
    @gem_plan_key = [e, @gem_to]
    @gem_plan = FmrbGems.plan(@gems, e["name"], FmrbGems.root_of(@gem_to), e)
  end

  def gems_changed
    @gem_inst = nil
    @gem_plan = nil
    @gem_plan_key = nil
  end

  def start_gem_install(a)
    if @gem_job || @job
      @note = "an install is running"
      return
    end
    e = gem_entry(a)
    unless e
      @note = "no list has #{a['name']} #{a['version']}"
      return
    end
    root = FmrbGems.root_of(@gem_to)
    gems_changed
    plan = FmrbGems.plan(@gems, e["name"], root, e)
    if plan.is_a?(String)
      @note = plan
      return
    end
    why = FmrbGems.room_problem(plan, root)
    if why
      @note = "not installed: #{why}"
      return
    end
    @gem_job = FmrbGemInstall.new(plan, root)
    @note = "getting #{e['name']}..."
  end

  def step_gem_install
    job = @gem_job
    before = job.progress
    job.step(60)
    msgs = job.messages
    if job.done?
      gems_changed
      @note = if job.ok?
                "installed #{job.entries.size} gem#{job.entries.size == 1 ? '' : 's'} to #{FmrbGems.where(job.root)} in #{job.ms / 1000}.#{job.ms % 1000 / 100} s."
              else
                "not installed: #{job.failed}"
              end
      Log.info("appstore: gems: #{@note} (#{job.files_done} files, #{job.bytes_done} bytes, #{job.ms} ms)")
      @gem_job = nil
      gems_then_apps(job)
      draw_screen
      return
    end
    @note = "getting #{job.progress}" unless msgs.empty? && before == job.progress
    draw_detail
    @gfx.present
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
      @note = "it is not installed"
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
    ["Remove #{name}?", n == 1 ? "Installed gem using it:" : "#{n} installed gems use it:", users.join(", ")]
  end

  def remove_gem_files(a)
    begin
      gone = FmrbGems.remove(a["name"], a["root"])
      @note = "removed #{a['name']}#{gone.size > 1 ? " (#{gone.size} copies)" : ''}."
    rescue => e
      @note = "could not remove all of it: #{e.message}"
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
    "needs Ruby gems (#{g.join(', ')}), which load on Modern and the browser only"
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
      @note = "an install is running"
      return true
    end
    app_to = target_root(plan.last) == AppStoreApp::SD_INSTALL_ROOT ? "sd" : "internal"
    root = FmrbGems.root_of(FmrbGems.default_to(app_to))
    gems_changed
    entries = FmrbGems.plan_names(@gems, names, plan.last["src"], root)
    if entries.is_a?(String)
      @note = "not installed: #{entries}"
      return true
    end
    return false if entries.empty?
    why = FmrbGems.room_problem(entries, root)
    if why
      @note = "not installed: gems: #{why}"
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
    to = c[:root] == FmrbGems::SD_ROOT ? "the SD card" : "this machine"
    n = e.size
    lines = ["Install #{c[:app]['name']} with #{n} gem#{n == 1 ? '' : 's'}?",
             "#{kb_text(total)} of gems to #{to}:"]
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
      @gfx.draw_text(x + 4, y + 17 + i * 10, t[0, cols].to_s, theme_fg, theme_bg)
      i += 1
    end
  end

  # Yes: the gems first (FmrbGemInstall), then the apps (step_gem_install
  # hands them on); No: nothing
  def close_gems_confirm(c, yes)
    unless yes
      @note = "not installed"
      return
    end
    @gem_job = FmrbGemInstall.new(c[:gems], c[:root])
    @after_gems = c[:plan]
    @note = "getting the gems of #{c[:app]['name']}..."
  end

  # The gems of an app are in (or failed): its apps go on, or nothing does
  def gems_then_apps(job)
    plan = @after_gems
    @after_gems = nil
    return unless plan
    unless job.ok?
      @note = "not installed: #{job.failed}"
      return
    end
    @with_gems = job.entries.size
    @queue = plan
    @installed = []
    next_job
  end

  # " with A, B" of an installed note, with the gems put in before the apps
  def with_gems_note(with)
    n = @with_gems
    @with_gems = nil
    return with unless n
    gems = "#{n} gem#{n == 1 ? '' : 's'}"
    with.empty? ? " with #{gems}" : "#{with} and #{gems}"
  end
end
