# Ruby gems installed on the board (doc/rack_server N4): the list's records
# for them, what is installed and where, and the install itself. Shared by
# the App Store (appstore.app.rb) and the shell's gem command
# (shell/shell_commands.rb), each taking this file with its "# combine:"
# line, so the two install in the same way and to the same places.
#
# Where (the roots require searches, first found first: picoruby-fmrb-const):
#
#   /mnt/sd/lib/ruby/gems   the SD card ("sd")
#   /home/lib/ruby/gems     the board's own storage ("internal")
#
# One directory a gem, NAME-VERSION, holding its lib/, its licence files and
# gem.json (the layout tools/fmrb_sd_gems.rb writes too). An install gathers
# the files in a hidden NAME-VERSION directory beside it (.NAME-VERSION.part),
# each checked against the list's size and sha256 as it arrives, gem.json
# last; only the complete directory takes the gem's place. So a fetch cut
# short leaves no half gem where require looks. What such a cut leaves
# behind is cleared the next time anything is installed or removed there.
#
# The list: the same registry.tsv the store reads for apps, with two kinds
# of record a store from before them skips (tools/fmrb_sd_gems.rb catalog):
#
#   G <TAB> name version licenses needs base sha256 mrb_root mrb_rites
#   H <TAB> path size sha256        a file of the gem above it
#
# A gem's .mrb files come in a set for each bytecode version (mrb_rites,
# the 4 characters after "RITE" at the head of a .mrb), under
# mrb/RRRR/lib/ in the list. An install takes the set of this VM's version
# (RITE_VERSION) into the gem's lib/ and writes that version into its
# gem.json (mrb_rite), which require checks before it uses them. The .mrb
# also name the root they were compiled for (mrb_root): they are fetched
# only when the gem goes to that root. Without a set for both, the gem goes
# in with its .rb only. A .mrb of a list from before the sets (beside its
# .rb, of no stated version) is never taken.
#
# A gem with a C library has one native/CPU.fnl for each CPU it was built
# for (doc/native_lib). An install takes the one of this machine's CPU, and
# a gem that has some but not that one is refused.
module FmrbGems
  SD_TOP = "/mnt/sd"
  SD_ROOT = "/mnt/sd/lib/ruby/gems"
  HOME_TOP = "/home"
  HOME_ROOT = "/home/lib/ruby/gems"
  MANIFEST = "gem.json"
  G_FIELDS = %w[name version licenses needs base sha256 mrb_root mrb_rites]
  # The board's own storage keeps this much free after an install (the
  # system and the user's files live there too). The estimate counts each
  # file and directory in whole blocks of the filesystem.
  KEEP_FREE = 65536
  BLOCK = 4096

  # Where the lists are (the store's own BASE_FILE, DEFAULT_BASE and
  # SOURCES_FILE: the same files, read the same way).
  DEFAULT_BASE = "https://raw.githubusercontent.com/family-mruby/family-mruby-apps/main/"
  BASE_FILE = "/home/appstore_base.txt"
  SOURCES_FILE = "/home/appstore_sources.txt"

  # What is said here is English for the shell; the store, whose screen
  # follows the machine's language, asks for that (follow_language).
  def self.follow_language
    @follow = true
  end

  # The sentence in the language shown. Literals rather than an FmrbI18n
  # table, whose words would stand in the VM: these stay in the program.
  def self.tr(en, ja)
    @follow && ::FmrbI18n.lang == "ja" ? ja : en
  end

  # The machines whose VM can load the CRuby gems: Modern boards, the
  # simulation, the native program and the browser (doc/rack_server N11b;
  # there the gems go to /home, the browser's storage). Not Retro.
  def self.supported?
    ::FmrbConst::HW_FAMILY == "modern"
  end

  # A card is in: its directory is there and has a size.
  def self.sd?
    return false unless File.directory?(::FmrbGems::SD_TOP)
    free = ::FmrbApp.free_bytes(::FmrbGems::SD_TOP)
    !free.nil? && free > 0
  rescue
    false
  end

  # "sd" when a card is in, else "internal" (2026-12-20 user). The gems of
  # an app go where the app goes (doc/rack_server N9b): app_to, the app's
  # place ("sd" or "internal"), decides when it is given.
  def self.default_to(app_to = nil)
    return app_to if app_to == "sd" || app_to == "internal"
    sd? ? "sd" : "internal"
  end

  def self.root_of(to)
    to == "sd" ? ::FmrbGems::SD_ROOT : ::FmrbGems::HOME_ROOT
  end

  def self.where(root)
    root == ::FmrbGems::SD_ROOT ? tr("sd", "SD") : tr("internal", "本体")
  end

  def self.top_of(root)
    root == ::FmrbGems::SD_ROOT ? ::FmrbGems::SD_TOP : ::FmrbGems::HOME_TOP
  end

  # [main list, added lists...], each a URL ending in a slash
  def self.sources
    main = begin
      File.exist?(::FmrbGems::BASE_FILE) ? File.read(::FmrbGems::BASE_FILE).to_s.strip : ""
    rescue
      ""
    end
    main = ::FmrbGems::DEFAULT_BASE if main.empty?
    main += "/" unless main.end_with?("/")
    list = [main]
    text = begin
      File.exist?(::FmrbGems::SOURCES_FILE) ? File.read(::FmrbGems::SOURCES_FILE).to_s : ""
    rescue
      ""
    end
    lines = text.split("\n")
    i = 0
    while i < lines.size
      u = lines[i].to_s.strip
      i += 1
      next if u.empty? || u.start_with?("#") || u.include?("\"") || u.include?(" ")
      next unless u.start_with?("http://") || u.start_with?("https://")
      u += "/" unless u.end_with?("/")
      list << u unless list.include?(u)
    end
    list
  end

  # ---- the list -------------------------------------------------------------

  # One G or H record (f: its fields, split) into gems. The gem being read
  # is the last of gems; an H record before any G is dropped.
  def self.take_record(f, gems, src)
    if f[0] == "G"
      g = { "kind" => "gem", "src" => src, "files" => [] }
      j = 0
      while j < ::FmrbGems::G_FIELDS.size
        g[::FmrbGems::G_FIELDS[j]] = f[j + 1].to_s
        j += 1
      end
      g["needs"] = g["needs"].empty? ? [] : g["needs"].split(",")
      unless name_ok?(g["name"]) && name_ok?(g["version"])
        Log.warn("gems: skipped a gem named #{g['name']}")
        gems << nil
        return
      end
      gems << g
    elsif f[0] == "H"
      g = gems.last
      return unless g
      g["files"] << { "path" => f[1].to_s, "size" => f[2].to_i, "sha256" => f[3].to_s }
    end
  end

  # The gems of a registry.tsv (its apps are left to the store). Read a line
  # at a time, keeping only the G and H lines: the whole list split into
  # lines, and a Hash for every file of every gem, made most of the shell's
  # peak (doc/rack_server N5). A gem's H lines are kept as they are, one
  # String a gem ("h_text"), and made into its files (files_of) only when it
  # is installed.
  def self.parse_tsv(text, src)
    n = text.bytesize
    e = text.byteindex("\n") || n
    return nil if n == 0 || text.byteslice(0, e).to_s.strip != "1"
    gems = []
    pos = e + 1
    h_from = nil
    while pos < n
      e = text.byteindex("\n", pos) || n
      k = text.getbyte(pos)
      if k == 72 # H
        h_from ||= pos
      else
        keep_h_text(gems, text, h_from, pos) if h_from
        h_from = nil
        take_record(text.byteslice(pos, e - pos).to_s.split("\t"), gems, src) if k == 71 # G
      end
      pos = e + 1
    end
    keep_h_text(gems, text, h_from, n) if h_from
    gems.compact
  end

  # The H lines from..to of text go with the gem read last (dropped when it
  # was skipped or there is none)
  def self.keep_h_text(gems, text, from, to)
    g = gems.last
    g["h_text"] = text.byteslice(from, to - from) if g
  end

  # The files of g ({"path", "size", "sha256"}), made from its H lines the
  # first time they are asked for (read back from the store's file when g
  # came from there: "list", appstore_file.rb)
  def self.files_of(g)
    l = g["list"]
    if l
      if g["files"].empty?
        one = [g]
        l.each_gem_file(g["at"]) { |f| take_record(f, one, nil) }
      end
      return g["files"]
    end
    t = g["h_text"]
    return g["files"] unless t
    g.delete("h_text")
    one = [g]
    n = t.bytesize
    pos = 0
    while pos < n
      e = t.byteindex("\n", pos) || n
      take_record(t.byteslice(pos, e - pos).to_s.split("\t"), one, nil) if e > pos
      pos = e + 1
    end
    g["files"]
  end

  # A gem's name or version as a directory name: letters, digits, "_", "-"
  # and ".", not starting with "." (no "/", nothing hidden).
  def self.name_ok?(s)
    n = s.bytesize
    return false if n < 1 || n > 64 || s.getbyte(0) == 46
    j = 0
    while j < n
      c = s.getbyte(j)
      ok = (c >= 97 && c <= 122) || (c >= 65 && c <= 90) || (c >= 48 && c <= 57) ||
           c == 95 || c == 45 || c == 46
      return false unless ok
      j += 1
    end
    true
  end

  # The first path of files that would land outside the gem's directory,
  # or nil
  def self.unsafe_path(files)
    i = 0
    while i < files.size
      p = files[i]["path"].to_s
      i += 1
      return tr("an empty name", "空の名前") if p.empty?
      return p if p.start_with?("/") || p.end_with?("/")
      parts = p.split("/")
      j = 0
      while j < parts.size
        pc = parts[j]
        return p if pc.empty? || pc == "." || pc == ".."
        j += 1
      end
    end
    nil
  end

  def self.outside_text(path, name)
    tr("the list puts #{path} outside #{name}", "一覧の #{path} が #{name} のフォルダの外を指しています")
  end

  def self.no_files_text(name)
    tr("the list has no files for #{name}", "一覧に #{name} のファイルがありません")
  end

  # The entry of name to install: the first list's that has it (the main
  # list first), its newest version there. gems: an Array of entries, or
  # what answers named(name) with one (the store's AppStoreList).
  def self.find(gems, name, src = nil)
    gems = gems.named(name) unless gems.is_a?(Array)
    best = nil
    i = 0
    while i < gems.size
      g = gems[i]
      i += 1
      next unless g["name"] == name
      next if src && g["src"] != src
      if best.nil?
        best = g
      elsif best["src"] == g["src"] && version_cmp(g["version"], best["version"]) > 0
        best = g
      end
    end
    best
  end

  # -1, 0 or 1, part by part as numbers ("2.10.0" > "2.9.1")
  def self.version_cmp(x, y)
    xs = x.to_s.split(".")
    ys = y.to_s.split(".")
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

  def self.version_part(s)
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

  # ---- what is installed ------------------------------------------------------

  # [{"name", "version", "root", "dir"}...] of both roots, by name (a gem in
  # both roots, or in two versions, is a row each)
  def self.installed
    out = []
    roots = [::FmrbGems::SD_ROOT, ::FmrbGems::HOME_ROOT]
    r = 0
    while r < roots.size
      root = roots[r]
      r += 1
      next unless File.directory?(root)
      names = Dir.children(root)
      i = 0
      while i < names.size
        d = names[i]
        i += 1
        next if d.start_with?(".")
        k = d.rindex("-")
        next unless k && k > 0
        dir = "#{root}/#{d}"
        next unless File.file?("#{dir}/#{::FmrbGems::MANIFEST}")
        out << { "name" => d[0, k].to_s, "version" => d[k + 1, d.length - k - 1].to_s,
                 "root" => root, "dir" => dir }
      end
    end
    out.sort { |a, b| a["name"] == b["name"] ? version_cmp(b["version"], a["version"]) : (a["name"] <=> b["name"]) }
  rescue => e
    Log.warn("gems: reading the installed gems: #{e.message}")
    []
  end

  # The newest installed version of name (either root), or nil
  def self.installed_version(name, list = nil)
    list ||= installed
    best = nil
    i = 0
    while i < list.size
      g = list[i]
      i += 1
      next unless g["name"] == name
      best = g["version"] if best.nil? || version_cmp(g["version"], best) > 0
    end
    best
  end

  # The names in gem.json's "needs" (read by hand: a JSON parse is slow on
  # a board and this is one short array)
  def self.needs_of(dir)
    text = File.read("#{dir}/#{::FmrbGems::MANIFEST}").to_s
    k = text.index("\"needs\"")
    return [] unless k
    a = text.index("[", k)
    b = a ? text.index("]", a) : nil
    return [] unless a && b
    out = []
    parts = text[a + 1, b - a - 1].to_s.split(",")
    i = 0
    while i < parts.size
      s = parts[i].strip
      i += 1
      s = s[1, s.length - 2].to_s if s.length >= 2 && s.start_with?("\"") && s.end_with?("\"")
      out << s unless s.empty?
    end
    out
  rescue
    []
  end

  # The names of the other installed gems that need name
  def self.users(name, list = nil)
    list ||= installed
    out = []
    i = 0
    while i < list.size
      g = list[i]
      i += 1
      next if g["name"] == name || out.include?(g["name"])
      out << g["name"] if needs_of(g["dir"]).include?(name)
    end
    out
  end

  # Remove every installed version of name (in root only, when given).
  # Each directory is first renamed to a hidden name, so require never sees
  # half of it. Returns the rows removed.
  def self.remove(name, root = nil)
    gone = []
    list = installed
    i = 0
    while i < list.size
      g = list[i]
      i += 1
      next unless g["name"] == name
      next if root && g["root"] != root
      sweep(g["root"])
      hidden = "#{g['root']}/.#{name}-#{g['version']}.old"
      remove_tree(hidden)
      File.rename(g["dir"], hidden)
      remove_tree(hidden)
      gone << g
    end
    gone
  end

  # What an install cut short left in root: a .part is never a whole gem,
  # so it goes; an .old whose gem is not in its place is the installed one
  # caught between the two renames, so it goes back.
  def self.sweep(root)
    return unless File.directory?(root)
    names = Dir.children(root)
    i = 0
    while i < names.size
      n = names[i]
      i += 1
      next unless n.start_with?(".")
      if n.end_with?(".part")
        Log.info("gems: #{root}/#{n} left by an install that did not finish; removed")
        remove_tree("#{root}/#{n}")
      elsif n.end_with?(".old")
        real = "#{root}/#{n[1, n.length - 5]}"
        if Dir.exist?(real)
          remove_tree("#{root}/#{n}")
        else
          File.rename("#{root}/#{n}", real)
        end
      end
    end
  rescue => e
    Log.warn("gems: cleaning #{root}: #{e.message}")
  end

  def self.remove_tree(dir)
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

  def self.mkdir_p(path)
    parts = path.split("/")
    cur = ""
    i = 0
    while i < parts.size
      pc = parts[i]
      i += 1
      next if pc.empty?
      cur = "#{cur}/#{pc}"
      Dir.mkdir(cur) unless Dir.exist?(cur)
    end
  end

  # ---- an install ---------------------------------------------------------------

  # [entries to install, needs first, name last] or a String saying why not.
  # A need already installed at the list's version or newer (in either
  # root) is not fetched again; the named gem is, unless that version is
  # already in root. top is the entry chosen (the store's selected row),
  # else the first list's newest.
  def self.plan(gems, name, root, top = nil)
    top ||= find(gems, name)
    return tr("no gem named #{name} in the lists", "#{name} という gem は一覧にありません") unless top
    list = installed
    i = 0
    while i < list.size
      g = list[i]
      i += 1
      if g["name"] == name && g["version"] == top["version"] && g["root"] == root
        return tr("#{name} #{top['version']} is already installed (#{where(root)})",
                  "#{name} #{top['version']} は入っています (#{where(root)})")
      end
    end
    out = []
    why = add_needs(gems, top, out, [name], list)
    return why if why
    out << top
    out
  end

  def self.add_needs(gems, g, out, seen, list)
    needs = g["needs"]
    i = 0
    while i < needs.size
      n = needs[i]
      i += 1
      next if seen.include?(n)
      seen << n
      dep = find(gems, n, g["src"]) || find(gems, n)
      unless dep
        return tr("#{g['name']} needs #{n}, which the lists do not have", "#{g['name']} に必要な #{n} が一覧にありません")
      end
      have = installed_version(n, list)
      next if have && version_cmp(have, dep["version"]) >= 0
      why = add_needs(gems, dep, out, seen, list)
      return why if why
      out << dep
    end
    nil
  end

  # [entries to install, needs first] for the gems an app uses (its
  # app_gems, names; doc/rack_server N8), or a String saying why not. A gem
  # installed at the list's version or newer (in either root) is not
  # fetched again, nor are its needs; an empty Array: all are there. src is
  # the app's list, whose gems are taken first. root, when given, is where
  # the app's gems go: for the board's own storage only the gems there
  # count as installed (one on the SD card is gone with the card, and the
  # app on the board would be left without it).
  def self.plan_names(gems, names, src = nil, root = nil)
    list = installed
    if root == ::FmrbGems::HOME_ROOT
      list = list.select { |g| g["root"] == root }
    end
    out = []
    seen = []
    i = 0
    while i < names.size
      n = names[i]
      i += 1
      next if seen.include?(n)
      seen << n
      g = (src && find(gems, n, src)) || find(gems, n)
      return tr("no gem named #{n} in the lists", "#{n} という gem は一覧にありません") unless g
      have = installed_version(n, list)
      next if have && version_cmp(have, g["version"]) >= 0
      why = add_needs(gems, g, out, seen, list)
      return why if why
      out << g
    end
    out
  end

  # The bytes of the files of g fetched for root
  def self.fetch_bytes(g, root)
    files = files_for(g, root)
    total = 0
    i = 0
    while i < files.size
      total += files[i]["size"].to_i
      i += 1
    end
    total
  end

  # This VM's bytecode version ("0400"), or "" where it cannot say
  def self.rite
    return "" unless Object.const_defined?(:RITE_VERSION)
    v = ::RITE_VERSION.to_s
    v.start_with?("RITE") ? v[4, v.length - 4].to_s : ""
  end

  # "mrb/RRRR/": the set of .mrb of g that this VM reads in root, or nil
  def self.mrb_set(g, root)
    return nil unless g["mrb_root"] == root
    r = rite
    return nil if r.empty?
    return nil unless g["mrb_rites"].to_s.split(",").include?(r)
    "mrb/#{r}/"
  end

  # The CPU whose machine code this machine runs ("esp32p4"), or nil where
  # there is none (the browser)
  def self.cpu
    Object.const_defined?(:NativeLib) ? ::NativeLib.cpu : nil
  end

  # The CPU a file of a gem is the machine code of, or nil for any other file
  def self.native_cpu(path)
    return nil unless path.start_with?("native/") && path.end_with?(".fnl")
    path[7, path.length - 11]
  end

  # Whether g has machine code, but none for this machine
  def self.no_native?(g)
    all = files_of(g)
    mine = cpu
    found = false
    i = 0
    while i < all.size
      c = native_cpu(all[i]["path"])
      i += 1
      next unless c
      return false if c == mine
      found = true
    end
    found
  end

  # The files of g to fetch for root ({"path", "size", "sha256"}, and "to"
  # where it goes in the gem when that is not its path): the .rb and the
  # rest, the machine code of this CPU only, and the set of .mrb of mrb_set
  # into lib/
  def self.files_for(g, root)
    all = files_of(g)
    set = mrb_set(g, root)
    mine = cpu
    out = []
    i = 0
    while i < all.size
      f = all[i]
      i += 1
      p = f["path"]
      c = native_cpu(p)
      next if c && c != mine
      if p.start_with?("mrb/")
        next unless set && p.start_with?(set) && p.length > set.length
        out << { "path" => p, "size" => f["size"], "sha256" => f["sha256"], "to" => p[set.length, p.length - set.length] }
      elsif !p.end_with?(".mrb")
        out << f
      end
    end
    out
  end

  # Whether the list has any .mrb for g (to say an install went without)
  def self.has_mrb?(g)
    all = files_of(g)
    i = 0
    while i < all.size
      return true if all[i]["path"].end_with?(".mrb")
      i += 1
    end
    false
  end

  # gem.json as fetched, with the version of the .mrb put in with it
  # (mrb_rite, the first key)
  def self.with_rite(body, r)
    return body if body.index("\"mrb_rite\"")
    k = body.index("{")
    return body unless k
    head = body[0, k + 1].to_s
    tail = body[k + 1, body.length - k - 1].to_s
    "#{head}\n  \"mrb_rite\": \"#{r}\",#{tail}"
  end

  # The bytes the entries take in root, every file and directory rounded up
  # to whole blocks (a file system gives no less)
  def self.estimate(entries, root)
    total = 0
    i = 0
    while i < entries.size
      files = files_for(entries[i], root)
      i += 1
      dirs = []
      j = 0
      while j < files.size
        f = files[j]
        j += 1
        total += (f["size"] + ::FmrbGems::BLOCK - 1) / ::FmrbGems::BLOCK * ::FmrbGems::BLOCK
        p = f["to"] || f["path"]
        k = p.rindex("/")
        while k
          p = p[0, k].to_s
          dirs << p unless dirs.include?(p)
          k = p.rindex("/")
        end
      end
      total += (dirs.size + 1) * 2 * ::FmrbGems::BLOCK
    end
    total
  end

  # nil when the entries can go in root, else why not: machine code of other
  # CPUs only, or no room. The board's own storage
  # must keep KEEP_FREE and must say how much it has; a card that cannot
  # say is tried (a full card fails the write and the install is undone).
  def self.install_problem(entries, root)
    i = 0
    while i < entries.size
      if no_native?(entries[i])
        n = entries[i]["name"]
        return tr("#{n} has no machine code for this machine", "#{n} にはこの端末用の機械語がありません")
      end
      i += 1
    end
    need = estimate(entries, root)
    free = ::FmrbApp.free_bytes(top_of(root))
    if root == ::FmrbGems::HOME_ROOT
      if free.nil?
        return tr("cannot tell the free space of #{::FmrbGems::HOME_TOP}", "#{::FmrbGems::HOME_TOP} の空きが分かりません")
      end
      need += ::FmrbGems::KEEP_FREE
    end
    return nil if free.nil? || free >= need
    tr("needs #{need / 1024} KB in #{where(root)}, #{free / 1024} KB free",
       "#{where(root)}に #{need / 1024} KB 要りますが、空きは #{free / 1024} KB です")
  end

  HEX = "0123456789abcdef"

  def self.hex(bin)
    out = ""
    i = 0
    n = bin.bytesize
    while i < n
      b = bin.getbyte(i)
      out << ::FmrbGems::HEX[b >> 4]
      out << ::FmrbGems::HEX[b & 15]
      i += 1
    end
    out
  end

  # A sha256 to update and finish, or nil where there is none to be had
  def self.new_digest
    return nil unless Object.const_defined?(:MbedTLS)
    ::MbedTLS::Digest.new(:sha256)
  end
end

# One file fetched straight to the disk: what arrives goes to path (and into
# digest, when one is given) and is let go, so the size of the file does not
# show in the VM (doc/store_stream_ja). The store's apps and pictures and the
# gems come in through this.
#
# Asked like FmrbNet.request: done? until it is true, then what came of it.
# The file is closed then, and holds only what came: the caller removes it
# when that is not all of it. More than max bytes are not taken: the fetch
# stops there, with bytes past max.
class FmrbDownload
  # Smaller pieces (a slow line brings them) are put together to at least
  # this much before a write
  WRITE_BYTES = 4096
  # What came so far, and why it could not be written (nil when it could)
  attr_reader :bytes, :write_error

  def initialize(url, path, max, digest = nil)
    @path = path
    @max = max
    @digest = digest
    @bytes = 0
    @buf = ""
    @out = nil
    @write_error = nil
    @closed = false
    # On a board all of it happens in here
    @req = ::FmrbNet.request(url) { |piece| take(piece) }
  end

  def done?
    return false unless @req.done?
    finish unless @closed
    true
  end

  # Whether the body came. An answer cut short counts, as it is its size
  # that tells: compare bytes with what the list says.
  def came?
    @bytes > 0 || @req.ok?
  end

  # Whether the server ended it as a good answer
  def ok?
    @req.ok?
  end

  # Why it did not come
  def error
    @req.error || ::FmrbGems.tr("status #{@req.status}", "応答 #{@req.status}")
  end

  def cancel
    @req.cancel
    close
  end

  # The next piece; false to stop the fetch
  def take(piece)
    @bytes += piece.bytesize
    return false if @bytes > @max
    @digest.update(piece) if @digest
    if @buf.empty? && piece.bytesize >= ::FmrbDownload::WRITE_BYTES
      put(piece)
    else
      @buf << piece
      @buf.bytesize < ::FmrbDownload::WRITE_BYTES || put(@buf)
    end
  end

  # An error stays here: in the browser take runs inside done?
  def put(data)
    @out ||= File.open(@path, "w")
    @out.write(data)
    @buf.replace("")
    true
  rescue => e
    @write_error = e.message
    false
  end

  # The rest, and a file for an empty body too
  def finish
    put(@buf) if came? && @write_error.nil? && @bytes <= @max && (@out.nil? || !@buf.empty?)
    close
  end

  def close
    @closed = true
    @out.close if @out
    @out = nil
  end
end

# The lists' gems, fetched one list a step (FmrbNet.request: on a board each
# fetch waits in the caller's task, as the store's do).
class FmrbGemCatalog
  attr_reader :gems, :errors

  def initialize
    @sources = ::FmrbGems.sources
    @i = 0
    @req = nil
    @gems = []
    @errors = []
  end

  def done?
    @i >= @sources.size
  end

  # One list fetched and read; true while there are more
  def step
    return false if done?
    url = @sources[@i]
    @req ||= ::FmrbNet.request(url + "registry.tsv")
    return true unless @req.done?
    req = @req
    @req = nil
    @i += 1
    if req.ok?
      got = ::FmrbGems.parse_tsv(req.body.to_s, url)
      if got.nil?
        @errors << "#{url}: not a list this understands"
      else
        @gems.concat(got)
      end
    else
      @errors << "#{url}: #{req.error || "status #{req.status}"}"
    end
    # A fetch leaves several copies of the list behind as garbage (the
    # reply is built up as it arrives): collect it before the next list or
    # the install piles more on top
    req = nil
    GC.start
    !done?
  end
end

# An install: the entries of FmrbGems.plan into root, a file at a time from
# step (each call works for up to budget_ms). messages hands out what was
# done since it was last asked (a line a gem, and the failure). A file that
# does not come (no answer, a bad status, the wrong size or sha256) is asked
# for again after a short wait, RETRIES times, before the install gives up:
# a network that drops for a moment no longer stops it (doc/rack_server N5).
class FmrbGemInstall
  RETRIES = 2
  # The wait before the first try again; the second waits twice as long
  RETRY_WAIT_MS = 500
  attr_reader :failed, :entries, :root, :files_done, :bytes_done

  def initialize(entries, root)
    @entries = entries
    @root = root
    @gi = 0
    @fi = 0
    @files = nil
    @req = nil
    @failed = nil
    @done = false
    @msgs = []
    @files_done = 0
    @bytes_done = 0
    @tries = 0
    @retry_at = nil
    @t0 = Machine.board_millis
    begin
      ::FmrbGems.mkdir_p(root)
      ::FmrbGems.sweep(root)
    rescue => e
      give_up(::FmrbGems.tr("cannot write in #{root}: #{e.message}", "#{root} に書き込めません: #{e.message}"))
    end
    return if @failed || ::FmrbGems.new_digest
    give_up(::FmrbGems.tr("no sha256 on this machine", "この端末では sha256 を計算できません"))
  end

  def done?
    @done
  end

  def ok?
    @done && @failed.nil?
  end

  def ms
    Machine.board_millis - @t0
  end

  def messages
    m = @msgs
    @msgs = []
    m
  end

  # "gem 2/9 rack 12/49"
  def progress
    g = @entries[@gi]
    return "" unless g && @files
    "#{g['name']} #{@fi}/#{@files.size} (gem #{@gi + 1}/#{@entries.size})"
  end

  # Stop: the gem being fetched is thrown away (the ones before it are in)
  def cancel
    give_up(::FmrbGems.tr("stopped", "中止しました")) unless @done
  end

  def step(budget_ms = 50)
    return false if @done
    t = Machine.board_millis
    while !@done
      step_one
      # waiting to try a file again: nothing to do until the next step
      break if @retry_at || Machine.board_millis - t >= budget_ms
    end
    !@done
  end

  def stage(g)
    "#{@root}/.#{g['name']}-#{g['version']}.part"
  end

  def step_one
    g = @entries[@gi]
    if @files.nil?
      @files = ::FmrbGems.files_for(g, @root)
      bad = ::FmrbGems.unsafe_path(@files)
      return give_up(::FmrbGems.outside_text(bad, g["name"])) if bad
      return give_up(::FmrbGems.no_files_text(g["name"])) if @files.empty?
      # gem.json last: a directory with it is a whole gem
      last = nil
      rest = []
      i = 0
      while i < @files.size
        f = @files[i]
        i += 1
        if f["path"] == ::FmrbGems::MANIFEST
          last = f
        else
          rest << f
        end
      end
      unless last
        return give_up(::FmrbGems.tr("the list has no #{::FmrbGems::MANIFEST} for #{g['name']}",
                                     "一覧に #{g['name']} の #{::FmrbGems::MANIFEST} がありません"))
      end
      rest << last
      @files = rest
      @fi = 0
      begin
        ::FmrbGems.remove_tree(stage(g))
        Dir.mkdir(stage(g))
      rescue => e
        return give_up(::FmrbGems.tr("cannot write in #{@root}: #{e.message}", "#{@root} に書き込めません: #{e.message}"))
      end
      return
    end
    f = @files[@fi]
    if @req.nil?
      return if @retry_at && Machine.board_millis < @retry_at
      @retry_at = nil
      @digest = ::FmrbGems.new_digest
      begin
        @path = staged_path(g, f["to"] || f["path"])
      rescue => e
        return cannot_write(g, f, e.message)
      end
      @req = ::FmrbDownload.new(g["src"].to_s + g["base"].to_s + f["path"].to_s, @path, f["size"], @digest)
      return
    end
    return unless @req.done?
    req = @req
    @req = nil
    return cannot_write(g, f, req.write_error) if req.write_error
    return try_again("#{g['name']}: #{f['path']}: #{req.error}") unless req.came?
    if req.bytes != f["size"]
      why = ::FmrbGems.tr("#{req.bytes}B, the list says #{f['size']}B", "大きさが #{req.bytes}B (一覧では #{f['size']}B)")
      return try_again("#{g['name']}: #{f['path']}: #{why}")
    end
    sum = ::FmrbGems.hex(@digest.finish)
    if sum != f["sha256"]
      why = ::FmrbGems.tr("the sha256 does not match the list", "sha256 が一覧と合いません")
      return try_again("#{g['name']}: #{f['path']}: #{why}")
    end
    if f["path"] == ::FmrbGems::MANIFEST && ::FmrbGems.mrb_set(g, @root)
      begin
        File.write(@path, ::FmrbGems.with_rite(File.read(@path), ::FmrbGems.rite))
      rescue => e
        return cannot_write(g, f, e.message)
      end
    end
    @tries = 0
    @files_done += 1
    @bytes_done += req.bytes
    @fi += 1
    finish_gem(g) if @fi >= @files.size
  end

  # The file did not come right: ask for it again after a wait, or give up
  # when it has been asked for RETRIES times more
  def try_again(why)
    return give_up(why) if @tries >= ::FmrbGemInstall::RETRIES
    @tries += 1
    @retry_at = Machine.board_millis + ::FmrbGemInstall::RETRY_WAIT_MS * @tries
    @msgs << "#{why}; trying again (#{@tries}/#{::FmrbGemInstall::RETRIES})"
    nil
  end

  def cannot_write(g, f, why)
    give_up("#{g['name']}: #{f['path']}: #{::FmrbGems.tr("cannot write (#{why})", "書き込めません (#{why})")}")
  end

  # Where path of g goes in the staging directory, its directories made
  def staged_path(g, path)
    dir = stage(g)
    parts = path.split("/")
    i = 0
    while i < parts.size - 1
      dir = "#{dir}/#{parts[i]}"
      Dir.mkdir(dir) unless Dir.exist?(dir)
      i += 1
    end
    "#{dir}/#{parts[parts.size - 1]}"
  end

  # The checked directory takes the gem's place; the installed copy of the
  # same version steps aside first and is put back if that fails, and the
  # other versions of it in this root go after.
  def finish_gem(g)
    full = "#{g['name']}-#{g['version']}"
    dir = "#{@root}/#{full}"
    old = "#{@root}/.#{full}.old"
    begin
      ::FmrbGems.remove_tree(old)
      had = Dir.exist?(dir)
      File.rename(dir, old) if had
      begin
        File.rename(stage(g), dir)
      rescue => e
        File.rename(old, dir) if had
        raise e
      end
      ::FmrbGems.remove_tree(old) if had
      others = ::FmrbGems.installed
      i = 0
      while i < others.size
        o = others[i]
        i += 1
        next unless o["name"] == g["name"] && o["root"] == @root && o["version"] != g["version"]
        hidden = "#{@root}/.#{o['name']}-#{o['version']}.old"
        File.rename(o["dir"], hidden)
        ::FmrbGems.remove_tree(hidden)
      end
    rescue => e
      return give_up(::FmrbGems.tr("cannot put #{full} in place (#{e.message})", "#{full} を置き換えられません (#{e.message})"))
    end
    mrb = ::FmrbGems.mrb_set(g, @root) || !::FmrbGems.has_mrb?(g) ? "" : ", without .mrb"
    @msgs << "#{full} -> #{::FmrbGems.where(@root)} (#{@files.size} files#{mrb})"
    @files = nil
    @gi += 1
    @done = true if @gi >= @entries.size
  end

  def give_up(why)
    @failed = why
    @done = true
    @msgs << why
    if @req
      @req.cancel
      @req = nil
    end
    g = @entries[@gi]
    if g
      begin
        ::FmrbGems.remove_tree(stage(g))
      rescue => e
        Log.warn("gems: could not clear #{stage(g)}: #{e.message}")
      end
    end
    nil
  end
end
