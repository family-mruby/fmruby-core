# Which installed apps need another one, for removing it (doc/archive/launcher_curation
# L2b). Shared by the App Store (default_app/appstore.app.rb takes this file
# with its "# combine:" line) and the desktop's launcher (a part of the
# desktop like the mixins beside it), so the two ask on the same condition
# and in the same words.
#
# The installed apps are in /app/usr/<id> and on the SD card,
# /mnt/sd/app/usr/<id> (doc/rack_server N9b); users_all asks both.
# The record is each installed app's own .app.toml (app_requires), read
# through the spawner's reader (FmrbApp.app_meta), which both engines of the
# desktop have. The store also counts what its list says an installed app
# needs; the launcher has no list, so only the files count there.
module FmrbAppDeps
  # The app directories under root (/app/usr), without the hidden ones (an
  # install in progress, /app/usr/.<id>.part). Empty without root. The rescue
  # hands back the same Array, so Spinel sees one type (an Array of String).
  def self.installed_ids(root)
    out = []
    dir = Dir.open(root)
    while (e = dir.read)
      out << e unless e.start_with?(".")
    end
    dir.close
    out
  rescue
    out
  end

  # Whether the app in root/other names id in its .app.toml's app_requires.
  def self.requires?(root, other, id)
    meta = FmrbApp.app_meta("#{root}/#{other}/#{other}.app.toml")
    return false unless meta
    reqs = meta["app_requires"]
    return false unless reqs
    reqs.split(" ").include?(id)
  end

  # The ids of the installed apps whose .app.toml needs id.
  def self.users(root, id)
    out = []
    ids = installed_ids(root)
    i = 0
    while i < ids.size
      other = ids[i]
      i += 1
      next if other == id
      out << other if requires?(root, other, id)
    end
    out
  end

  # Where the store puts apps (doc/rack_server N9b): the board's own storage,
  # then the SD card. A literal, not a constant: the desktop keeps a constant
  # Array in its pool.
  def self.roots
    ["/app/usr", "/mnt/sd/app/usr"]
  end

  # The ids of the installed apps, in either place, whose .app.toml needs id
  # (each once)
  def self.users_all(id)
    out = []
    rs = roots
    r = 0
    while r < rs.size
      found = users(rs[r], id)
      r += 1
      i = 0
      while i < found.size
        out << found[i] unless out.include?(found[i])
        i += 1
      end
    end
    out
  end

  # The question, three lines: what goes, and who uses it. English is the
  # store's own words (the store speaks English); ja is for the desktop.
  def self.question_lines(name, users, ja)
    n = users.size
    if ja
      used = n == 1 ? "これを使うアプリが入っています:" : "これを使うアプリが #{n} 本入っています:"
      return ["#{name} を削除しますか?", used, users.join(", ")]
    end
    used = n == 1 ? "Installed app using it:" : "#{n} installed apps use it:"
    ["Remove #{name}?", used, users.join(", ")]
  end
end
