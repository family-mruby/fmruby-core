# The lists as the store keeps them: in a file, not in the VM.
#
# What a list takes in the VM must not follow how many apps it has
# (doc/retro_store_fix). The lines the store uses go to a file as they
# arrive, a few KB at a time; the VM holds ENTRY bytes an app -- where its
# line is, which list it is of, whether it is in development -- and the
# records of the rows being looked at are read back from the file.
#
# The file is in /tmp, which is RAM: nothing is written to the flash. When it
# is full, or a list is cut short, what came is shown and cut says so.
#
# A part of the App Store (appstore.app.rb), read before it.
class AppStoreList
  # The longest line taken; a longer one is skipped
  LINE_MAX = 8192
  READ_BYTES = 2048
  # An entry, in 6-bit digits written as the characters from "0" on (plain
  # ASCII, so byteindex may start anywhere): 4 of the id's or name's hash, 4
  # of the offset, 2 of the list's number, 1 flag ("1" in development)
  ENTRY = 11
  DIGITS = "0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`abcdefghijklmno"
  # What the entries may take in the VM (44 KB each for apps and gems); a
  # row's number also has to fit in two digits (AppStoreApp#find_view)
  MAX_ENTRIES = 4000
  # What the file may take of /tmp: the rest of the machine uses it too
  # (Retro 448 KB, Modern 1984 KB)
  FILE_MAX_RETRO = 384 * 1024
  FILE_MAX_MODERN = 1536 * 1024

  attr_reader :path, :cut
  # The apps, the ones of them in development, and the gems: of the lists
  # taken in whole (end_list). Those of the one coming in are not counted.
  attr_reader :size, :hidden, :gem_count

  def initialize(path, with_gems, max = nil)
    @path = path
    @with_gems = with_gems
    @max = max || (::FmrbConst::HW_FAMILY == "retro" ? FILE_MAX_RETRO : FILE_MAX_MODERN)
    @apps = ""
    @gems = ""
    @urls = []
    @bytes_out = 0
    @devs = 0
    @cut = nil
    settle
    @full = false
    @out = nil
    @carry = ""
    drop
  end

  # The file goes; the entries are of no use after it.
  def drop
    close_out
    @buf = nil
    File.delete(@path) if File.exist?(@path)
  rescue => e
    Log.warn("appstore: #{@path}: #{e.message}")
  end

  def settle
    @size = @apps.bytesize / ENTRY
    @gem_count = @gems.bytesize / ENTRY
    @hidden = @devs
  end

  # ---- taking a list in ---------------------------------------------------

  def begin_list(i, url)
    @src = i
    @urls[i] = url
    @carry = ""
    @head = nil           # the version line: nil not read yet, else true/false
    @skipping = false     # inside a line longer than LINE_MAX
    @in_app = false       # the lines now are of an app that was taken
    @in_gem = false
    @cut = @full ? no_room_text : nil
    @apps_before = @apps.bytesize
    @gems_before = @gems.bytesize
    @bytes = 0
  end

  def no_room_text
    FmrbGems.tr("no room left in /tmp", "/tmp に空きがありません")
  end

  # Whether anything of the list being taken in came
  def any?
    @bytes > 0
  end

  # false when the list is not one this store understands
  def understood?
    @head == true
  end

  def new_apps
    (@apps.bytesize - @apps_before) / ENTRY
  end

  def new_gems
    (@gems.bytesize - @gems_before) / ENTRY
  end

  # The next bytes of the list. false when no more are wanted.
  def take(piece)
    @bytes += piece.bytesize
    return false if @full || @head == false
    buf = @carry.empty? ? piece : @carry + piece
    n = buf.bytesize
    pos = 0
    from = nil
    while (e = buf.byteindex("\n", pos))
      if @skipping
        @skipping = false
        keep = false
      else
        keep = take_line(buf, pos, e, from ? @bytes_out + pos - from : @bytes_out)
      end
      if keep
        from ||= pos
      elsif from
        put(buf, from, pos)
        from = nil
      end
      pos = e + 1
      return false if @full || @head == false
    end
    put(buf, from, pos) if from
    # The buffers go now: the collector counts objects, not bytes.
    old = @carry
    if n - pos > LINE_MAX || @skipping
      too_long unless @skipping
      @carry = ""
    else
      @carry = "" + buf.byteslice(pos, n - pos).to_s
    end
    old.replace("") unless old.empty?
    buf.replace("") unless buf.equal?(piece)
    !@full
  end

  # The list is over; why says what stopped it before its end, or nil.
  def end_list(why = nil)
    take("\n") if why.nil? && !@carry.empty? && !@full
    @carry = ""
    close_out
    @buf = nil
    if why && understood?
      @cut = why
      # The last one may have lost some of its files
      drop_last if new_apps > 0 || new_gems > 0
    end
    settle
  end

  # A line longer than any real one: left out, and what follows it is not
  # the app's before it.
  def too_long
    @skipping = true
    @in_app = false
    @in_gem = false
    @cut = FmrbGems.tr("a line is too long", "長すぎる行があります")
    Log.warn("appstore: skipped a line of more than #{LINE_MAX} bytes")
  end

  # Whether the line pos...e of buf goes to the file (it lands at offset at)
  def take_line(buf, pos, e, at)
    if @head.nil?
      @head = buf.byteslice(pos, e - pos).to_s.strip == AppStoreApp::TSV_VERSION
      return false
    end
    return false if e == pos
    return false unless e == pos + 1 || buf.getbyte(pos + 1) == 9
    k = buf.getbyte(pos)
    case k
    when 65 # A
      @in_app = take_app(buf, pos, e, at)
    when 70, 73, 81 # F I Q
      @in_app
    when 71 # G
      @with_gems && (@in_gem = take_gem(buf, pos, e, at))
    when 72 # H
      @with_gems && @in_gem
    else
      false
    end
  end

  # Field n of the line pos...e (the kind is field 0)
  def field(buf, pos, e, n)
    while n > 0
      t = buf.byteindex("\t", pos)
      return "" if t.nil? || t >= e
      pos = t + 1
      n -= 1
    end
    t = buf.byteindex("\t", pos)
    t = e if t.nil? || t > e
    "" + buf.byteslice(pos, t - pos).to_s
  end

  STAGE_FIELD = AppStoreApp::A_FIELDS.index("stage") + 1

  def take_app(buf, pos, e, at)
    id = field(buf, pos, e, 1)
    # The id names a directory under /app/usr, so a list (anyone's, now that
    # lists can be added) cannot be allowed one that leaves it.
    unless AppStoreApp.app_id?(id)
      Log.warn("appstore: skipped an app with the id #{id}")
      return false
    end
    dev = field(buf, pos, e, STAGE_FIELD) == "dev"
    return false unless room_for_entry?(@apps)
    add_entry(@apps, id, at, dev)
    @devs += 1 if dev
    true
  end

  def take_gem(buf, pos, e, at)
    name = field(buf, pos, e, 1)
    unless FmrbGems.name_ok?(name) && FmrbGems.name_ok?(field(buf, pos, e, 2))
      Log.warn("gems: skipped a gem named #{name}")
      return false
    end
    return false unless room_for_entry?(@gems)
    add_entry(@gems, name, at, false)
    true
  end

  def room_for_entry?(ix)
    return true if ix.bytesize < MAX_ENTRIES * ENTRY
    @cut = FmrbGems.tr("more than #{MAX_ENTRIES} entries", "#{MAX_ENTRIES} 件を超えました")
    @full = true
    false
  end

  # from...to of buf at the end of the file
  def put(buf, from, to)
    len = to - from
    ok = @bytes_out + len <= @max
    if ok
      s = buf.byteslice(from, len).to_s
      begin
        @out ||= File.open(@path, @bytes_out == 0 ? "w" : "a")
        ok = @out.write(s) == len
      rescue => e
        Log.warn("appstore: #{@path}: #{e.message}")
        ok = false
      end
      s.replace("")
    end
    if ok
      @bytes_out += len
    else
      @full = true
      @cut = no_room_text
      drop_last while last_at >= @bytes_out
      drop_last if new_apps > 0 || new_gems > 0
    end
  end

  def close_out
    @out.close if @out
  rescue => e
    Log.warn("appstore: #{@path}: #{e.message}")
  ensure
    @out = nil
  end

  # ---- the entries --------------------------------------------------------

  def self.digits(v, n)
    out = ""
    while n > 0
      n -= 1
      out << DIGITS.byteslice((v >> (6 * n)) & 63, 1)
    end
    out
  end

  def self.number(s, pos, n)
    v = 0
    while n > 0
      v = v * 64 + s.getbyte(pos) - 48
      pos += 1
      n -= 1
    end
    v
  end

  def self.hash_of(id)
    h = 0
    i = 0
    n = id.bytesize
    while i < n
      h = (h * 31 + id.getbyte(i)) & 0xffffff
      i += 1
    end
    digits(h, 4)
  end

  def add_entry(ix, id, at, dev)
    ix << AppStoreList.hash_of(id) << AppStoreList.digits(at, 4) << AppStoreList.digits(@src, 2) << (dev ? "1" : "0")
  end

  def offset(ix, i)
    AppStoreList.number(ix, i * ENTRY + 4, 4)
  end

  def source(ix, i)
    AppStoreList.number(ix, i * ENTRY + 8, 2)
  end

  # The offset of the entry added last, or -1
  def last_at
    a = @apps.empty? ? -1 : offset(@apps, @apps.bytesize / ENTRY - 1)
    g = @gems.empty? ? -1 : offset(@gems, @gems.bytesize / ENTRY - 1)
    a > g ? a : g
  end

  def drop_last
    at = last_at
    return if at < 0
    last = @apps.bytesize / ENTRY - 1
    if last >= 0 && offset(@apps, last) == at
      @devs -= 1 if dev?(last)
      @apps = @apps.byteslice(0, @apps.bytesize - ENTRY).to_s
    else
      @gems = @gems.byteslice(0, @gems.bytesize - ENTRY).to_s
    end
  end

  def dev?(i)
    @apps.getbyte(i * ENTRY + 10) == 49
  end

  # The numbers of the entries of ix whose hash is id's (almost always its
  # own; the reader compares the id itself)
  def matches(ix, count, id)
    out = []
    h = AppStoreList.hash_of(id)
    pos = 0
    while (k = ix.byteindex(h, pos)) && k < count * ENTRY
      if k % ENTRY == 0
        out << k / ENTRY
        pos = k + ENTRY
      else
        pos = k + 1
      end
    end
    out
  end

  # ---- reading back -------------------------------------------------------

  # The line at offset at, without its end; nil at the end of the file. The
  # last READ_BYTES read are kept, so lines asked for in order are one read
  # for many.
  def line_at(at)
    return nil if at >= @bytes_out
    want = READ_BYTES
    while true
      if @buf && at >= @buf_at && at < @buf_at + @buf.bytesize
        e = @buf.byteindex("\n", at - @buf_at)
        # A copy: a slice would keep all of @buf for as long as any field of
        # the line is kept
        return text("" + @buf.byteslice(at - @buf_at, e - at + @buf_at).to_s) if e
      end
      return nil if want > LINE_MAX * 4
      f = File.open(@path, "r")
      begin
        f.seek(at)
        @buf = f.read(want).to_s
        @buf_at = at
      ensure
        f.close
      end
      want *= 4
    end
  end

  # The regression tool's Ruby reads bytes as bytes; the boards' has one kind
  # of String.
  def text(s)
    s.respond_to?(:force_encoding) ? s.force_encoding("UTF-8") : s
  end

  # The app of entry i: the fields of its A line, and where it is (at) in
  # which list (list) for its other lines. nil when the file is gone.
  def app(i)
    at = offset(@apps, i)
    f = line_at(at).to_s.split("\t")
    a = {}
    fields = AppStoreApp::A_FIELDS
    j = 0
    while j < fields.size
      a[fields[j]] = f[j + 1].to_s
      j += 1
    end
    a["env"] = a["env"].split(",")
    a["requires"] = a["requires"].split(",")
    a["gems"] = a["gems"].split(",")
    a["src_i"] = source(@apps, i)
    a["src"] = @urls[a["src_i"]]
    a["list"] = self
    a["at"] = at
    a["id"].empty? ? nil : a
  rescue => e
    Log.warn("appstore: reading the list back: #{e.message}")
    nil
  end

  # The numbers of the apps with this id, in order
  def find(id)
    m = matches(@apps, @size, id)
    out = []
    i = 0
    while i < m.size
      a = app(m[i])
      out << m[i] if a && a["id"] == id
      i += 1
    end
    out
  end

  def src_url(i)
    @urls[source(@apps, i)]
  end

  # The next line of kind (its byte) of the record at (of an app or a gem)
  # from offset pos on: [its fields, the offset after it], or nil when the
  # record has no more.
  def next_line(kind, pos)
    while (line = line_at(pos))
      k = line.getbyte(0)
      return nil if k == 65 || k == 71
      pos += line.bytesize + 1
      return [line.split("\t"), pos] if k == kind
    end
    nil
  end

  # The offset after the first line of the record at
  def body_at(at)
    line = line_at(at)
    line ? at + line.bytesize + 1 : @bytes_out
  end

  # ---- the gems, as FmrbGems asks for them (in place of its Array) --------

  def gem(i)
    at = offset(@gems, i)
    out = []
    FmrbGems.take_record(line_at(at).to_s.split("\t"), out, @urls[source(@gems, i)])
    g = out[0]
    return nil unless g
    g["list"] = self
    g["at"] = at
    g
  rescue => e
    Log.warn("appstore: reading the list back: #{e.message}")
    nil
  end

  # The gems of this name, in order (FmrbGems.find)
  def named(name)
    m = matches(@gems, @gem_count, name)
    out = []
    i = 0
    while i < m.size
      g = gem(m[i])
      out << g if g && g["name"] == name
      i += 1
    end
    out
  end

  # The H lines of the gem at, each to the block split (FmrbGems.files_of)
  def each_gem_file(at)
    pos = body_at(at)
    while (r = next_line(72, pos))
      yield r[0]
      pos = r[1]
    end
  end
end
