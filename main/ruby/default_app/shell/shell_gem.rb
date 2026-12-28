# The gem command (doc/rack_server N4): Ruby gems on this machine, from the
# same lists the App Store reads, through the same installer
# (common/fmrb_gems.rb, taken by shell.app.rb's "# combine:" line).
#
#   gem list                               what is installed, and where
#   gem search [word]                      the gems of the lists
#   gem install NAME [--to sd|internal]    with what it needs
#   gem remove NAME [-f] [--from sd|internal]
#
# Fetching the lists and the files runs from on_update (tick_gem), a few
# files a frame, so the window keeps drawing; Ctrl+C stops it.
module ShellGemMixin
  GEM_USAGE = "Usage: gem list | gem search [word] | gem install NAME [--to sd|internal] | gem remove NAME [-f] [--from sd|internal]"
  # How long one on_update may spend fetching
  GEM_STEP_MS = 60

  def cmd_gem(args)
    unless FmrbGems.supported?
      @history << "gem: this machine cannot load Ruby gems"
      return
    end
    if @gem_op
      @history << "gem: still working (Ctrl+C stops it)"
      return
    end
    sub = args[0].to_s
    if sub == "list"
      gem_list
    elsif sub == "search"
      gem_fetch_then(:search, args[1].to_s, nil)
    elsif sub == "install"
      gem_install_args(args)
    elsif sub == "remove" || sub == "uninstall"
      gem_remove_args(args)
    else
      @history << GEM_USAGE
    end
  end

  def gem_list
    list = FmrbGems.installed
    if list.empty?
      @history << "gem: none installed"
      return
    end
    i = 0
    while i < list.size
      g = list[i]
      i += 1
      @history << "#{g['name']} #{g['version']} (#{FmrbGems.where(g['root'])})"
    end
  end

  # [where or nil, the words left], where from "--to X" (or "--from X")
  def gem_place_opt(args, flag)
    rest = []
    where = nil
    i = 1
    while i < args.size
      a = args[i]
      i += 1
      if a == flag
        where = args[i].to_s
        i += 1
      else
        rest << a
      end
    end
    [where, rest]
  end

  def gem_install_args(args)
    to, rest = gem_place_opt(args, "--to")
    if rest.size != 1 || (to && to != "sd" && to != "internal")
      @history << "Usage: gem install NAME [--to sd|internal]"
      return
    end
    if to == "sd" && !FmrbGems.sd?
      @history << "gem: no SD card"
      return
    end
    to ||= FmrbGems.default_to
    gem_fetch_then(:install, rest[0], to)
  end

  def gem_remove_args(args)
    from, rest = gem_place_opt(args, "--from")
    force = rest.include?("-f")
    rest.delete("-f")
    if rest.size != 1 || (from && from != "sd" && from != "internal")
      @history << "Usage: gem remove NAME [-f] [--from sd|internal]"
      return
    end
    name = rest[0]
    root = from ? FmrbGems.root_of(from) : nil
    list = FmrbGems.installed
    users = FmrbGems.users(name, list)
    # Only the last copy matters: with one left in the other root, require
    # still finds it.
    left = 0
    i = 0
    while i < list.size
      left += 1 if list[i]["name"] == name && root && list[i]["root"] != root
      i += 1
    end
    if !force && left == 0 && !users.empty?
      @history << "gem: #{users.join(', ')} need#{users.size == 1 ? 's' : ''} #{name} (gem remove -f #{name} removes it anyway)"
      return
    end
    begin
      gone = FmrbGems.remove(name, root)
    rescue => e
      @history << "gem: could not remove all of #{name}: #{e.message}"
      return
    end
    if gone.empty?
      @history << "gem: #{name} is not installed#{from ? " (#{from})" : ''}"
      return
    end
    i = 0
    while i < gone.size
      @history << "removed #{gone[i]['name']} #{gone[i]['version']} (#{FmrbGems.where(gone[i]['root'])})"
      i += 1
    end
  end

  def gem_fetch_then(what, word, to)
    @history << "gem: reading the lists..."
    @gem_op = { what: what, word: word, to: to, cat: FmrbGemCatalog.new, inst: nil,
                t0: Machine.board_millis, lists_ms: 0 }
  end

  def gem_cancel
    return false unless @gem_op
    @gem_op[:inst].cancel if @gem_op[:inst]
    gem_messages
    append_output("gem: stopped")
    @gem_op = nil
    true
  end

  def tick_gem
    op = @gem_op
    return unless op
    inst = op[:inst]
    if inst
      inst.step(GEM_STEP_MS)
      gem_messages
      return unless inst.done?
      if inst.ok?
        append_output("gem: installed #{inst.entries.size} gem#{inst.entries.size == 1 ? '' : 's'}, #{inst.files_done} files, #{inst.bytes_done} bytes in #{inst.ms} ms (reading the lists before it #{op[:lists_ms]} ms)")
      else
        append_output("gem: not installed")
      end
      @gem_op = nil
      return
    end
    cat = op[:cat]
    t = Machine.board_millis
    while cat.step
      break if Machine.board_millis - t >= GEM_STEP_MS
    end
    return unless cat.done?
    op[:lists_ms] = Machine.board_millis - op[:t0]
    i = 0
    while i < cat.errors.size
      append_output("gem: #{cat.errors[i]}")
      i += 1
    end
    if op[:what] == :search
      gem_search_out(cat.gems, op[:word])
      @gem_op = nil
      return
    end
    root = FmrbGems.root_of(op[:to])
    plan = FmrbGems.plan(cat.gems, op[:word], root)
    if plan.is_a?(String)
      append_output("gem: #{plan}")
      @gem_op = nil
      return
    end
    why = FmrbGems.install_problem(plan, root)
    if why
      append_output("gem: not installed: #{why}")
      @gem_op = nil
      return
    end
    names = []
    i = 0
    while i < plan.size
      names << "#{plan[i]['name']} #{plan[i]['version']}"
      i += 1
    end
    append_output("gem: installing to #{op[:to]}: #{names.join(', ')}")
    op[:inst] = FmrbGemInstall.new(plan, root)
    op[:cat] = nil
  end

  def gem_messages
    inst = @gem_op ? @gem_op[:inst] : nil
    return unless inst
    m = inst.messages
    i = 0
    while i < m.size
      append_output(m[i])
      i += 1
    end
  end

  def gem_search_out(gems, word)
    list = FmrbGems.installed
    n = 0
    i = 0
    while i < gems.size
      g = gems[i]
      i += 1
      next unless word.empty? || g["name"].include?(word)
      have = FmrbGems.installed_version(g["name"], list)
      mark = have ? (have == g["version"] ? " [installed]" : " [have #{have}]") : ""
      needs = g["needs"].empty? ? "" : ", needs #{g['needs'].join(' ')}"
      append_output("#{g['name']} #{g['version']} (#{g['licenses']}#{needs})#{mark}")
      n += 1
    end
    append_output(n == 0 ? "gem: no gems#{word.empty? ? '' : " match #{word}"}" : "gem: #{n} found")
  end
end
