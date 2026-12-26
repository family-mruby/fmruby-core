# Whether an app can go on this machine (firmware, screen, heap, gems), and
# the other apps it needs installed with it.
#
# A part of AppStoreApp (appstore.app.rb), read before it.
class AppStoreApp < FmrbApp
  def fits?(a)
    blocked_reason(a).nil?
  end

  # Every field arrives as a string from the list, and an empty one means
  # "not said" rather than zero.
  def num(a, key)
    v = a[key]
    return nil if v.nil?
    v = v.to_s
    return nil if v.empty?
    v.to_i
  end

  # nil when it can run here, otherwise the reason in one short line.
  def blocked_reason(a)
    if os_too_old?(a)
      return tr("needs firmware #{a['min_os']}+ (this: #{os_version})",
                "ファームウェア #{a['min_os']} 以降が必要です (この端末は #{os_version})")
    end
    mw = num(a, "min_width")
    return tr("needs #{mw}px wide", "画面の幅が #{mw}px 必要です") if mw && mw > @info[:w]
    mh = num(a, "min_height")
    return tr("needs #{mh}px tall", "画面の高さが #{mh}px 必要です") if mh && mh > @info[:h]
    kb = heap_kb(a)
    return tr("needs #{kb}KB heap", "メモリが #{kb}KB 必要です") if kb && kb > @info[:large]
    gems_blocked(a)
  end

  # True when the list names the machines the app was run on and this kind is
  # not among them. Shown as a note only (2026-12-12): it does not block.
  def unchecked_here?(a)
    envs = a["env"]
    envs.is_a?(Array) && !envs.empty? && !envs.include?(@env)
  end

  # ---- the firmware version ----------------------------------------------

  def os_version
    ::FmrbConst::OS_VERSION.to_s
  end

  # True when the app says it needs a newer firmware than this one. An app
  # that says nothing (min_os empty) runs on any.
  def os_too_old?(a)
    want = a["min_os"].to_s
    return false if want.empty?
    version_cmp(os_version, want) < 0
  end

  # -1, 0 or 1, comparing "3.2.0" with "3.10.1" part by part as numbers.
  # A part's leading digits are its number ("0-dev" is 0); a missing part
  # is 0.
  def version_cmp(x, y)
    xs = x.split(".")
    ys = y.split(".")
    n = xs.size > ys.size ? xs.size : ys.size
    i = 0
    while i < n
      a = version_part(xs[i])
      b = version_part(ys[i])
      return -1 if a < b
      return 1 if a > b
      i += 1
    end
    0
  end

  def version_part(s)
    return 0 if s.nil?
    n = 0
    i = 0
    while i < s.bytesize
      c = s.getbyte(i)
      break if c < 48 || c > 57
      n = n * 10 + (c - 48)
      i += 1
    end
    n
  end

  # ---- dependencies -------------------------------------------------------
  #
  # An app may need others installed beside it (the AREA512 games need
  # AREA512 Launcher, which holds the layer they run on). Installing it puts
  # in the ones that are missing first, without asking; the details say so
  # beforehand. Removing it leaves them. Removing one of them asks first when
  # an installed app still uses it (doc/area512_compat A5, 2026-12-06).
  #
  # The list may also say the oldest version of a dependency the app works
  # with (its Q lines, requires_min). An installed copy older than that is
  # updated first, the same way; a list whose copy is older than that cannot
  # give the app what it needs, and installing stops with the reason
  # (doc/app_requires_version).

  # The row for id: the one of list src when that list has it, otherwise
  # the first (the main list's when it has one).
  def app_by_id(id, src = nil)
    nums = @list.find(id)
    return nil if nums.empty?
    i = 0
    while i < nums.size
      return @list.app(nums[i]) if src.nil? || @list.src_url(nums[i]) == src
      i += 1
    end
    @list.app(nums[0])
  end

  # [the apps to install before a, dependencies of dependencies first], or a
  # String saying why it cannot be done. Only the ones not installed yet, and
  # the installed ones older than the lowest version a asks for.
  def install_plan(a)
    plan = []
    why = add_dependencies(a, plan, [a["id"].to_s])
    why || plan
  end

  def add_dependencies(a, plan, seen)
    reqs = a["requires"]
    return nil unless reqs.is_a?(Array)
    i = 0
    while i < reqs.size
      id = reqs[i].to_s
      i += 1
      next if id.empty? || seen.include?(id)
      seen << id
      want = min_version(a, id)
      have = installed_version(id)
      next if have && (want.empty? || version_cmp(have, want) >= 0)
      dep = app_by_id(id, a["src"])
      return tr("needs #{id}, which the list does not have", "必要な #{id} が一覧にありません") unless dep
      if !want.empty? && version_cmp(dep["version"].to_s, want) < 0
        return tr("needs #{dep['name']} #{want}+, the list has #{dep['version']}",
                  "#{plain_name(dep)} #{want} 以降が必要ですが、一覧にあるのは #{dep['version']} です")
      end
      why = blocked_reason(dep)
      return tr("needs #{dep['name']}: #{why}", "必要な #{plain_name(dep)} が入りません: #{why}") if why
      why = add_dependencies(dep, plan, seen)
      return why if why
      plan << dep
    end
    nil
  end

  # The lowest version of id that a works with, or "" when it names none.
  def min_version(a, id)
    pos = a["list"].body_at(a["at"])
    while (r = a["list"].next_line(81, pos)) # Q
      return r[0][2].to_s if r[0][1] == id
      pos = r[1]
    end
    ""
  end

  # What installing a would also put in, as the details say it ("also
  # installs X, Y" and "also updates Z to 1.2.0"), or nil when nothing.
  def dependency_note(a)
    reqs = a["requires"]
    return nil unless reqs.is_a?(Array) && !reqs.empty?
    plan = install_plan(a)
    return nil unless plan.is_a?(Array) && !plan.empty?
    adds = []
    ups = []
    i = 0
    while i < plan.size
      dep = plan[i]
      i += 1
      if installed_version(dep["id"].to_s)
        ups << tr("#{dep['name']} to #{dep['version']}", "#{plain_name(dep)} を #{dep['version']} に")
      else
        adds << plain_name(dep)
      end
    end
    parts = []
    parts << tr("also installs #{adds.join(', ')}", "#{adds.join(', ')} も入れます") unless adds.empty?
    parts << tr("also updates #{ups.join(', ')}", "#{ups.join(', ')}更新します") unless ups.empty?
    parts.join(tr(", ", "、"))
  end

  # The names of the installed apps that need id: their own .app.toml says so
  # (FmrbAppDeps, the launcher's condition too), or the list this store read
  # says so for an app installed from a list that said more than its file.
  # Both places apps are in (FmrbAppDeps.roots), each id once.
  def dependents(id)
    names = []
    seen = []
    roots = FmrbAppDeps.roots
    r = 0
    while r < roots.size
      root = roots[r]
      r += 1
      ids = FmrbAppDeps.installed_ids(root)
      i = 0
      while i < ids.size
        other = ids[i]
        i += 1
        next if other == id || seen.include?(other)
        next unless FmrbAppDeps.requires?(root, other, id) || listed_requires?(other, id)
        seen << other
        entry = app_by_id(other)
        names << (entry ? plain_name(entry) : other)
      end
    end
    names
  end

  def listed_requires?(other, id)
    entry = app_by_id(other)
    listed = entry ? entry["requires"] : nil
    listed.is_a?(Array) && listed.include?(id)
  end

  # The number for this machine's object model: boards are 32-bit, the
  # simulator and the browser share the linux pool sizes.
  def heap_kb(a)
    num(a, (@env == "web") ? "heap_linux" : "heap_esp32")
  end

end
