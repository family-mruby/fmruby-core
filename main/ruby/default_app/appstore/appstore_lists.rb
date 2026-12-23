# The App Store's lists: which ones are read (the main one and those the
# user added), fetching and reading them (registry.tsv), and the Lists face.
#
# A part of AppStoreApp (appstore.app.rb), read before it.
class AppStoreApp < FmrbApp
  def base
    return @base if @base
    b = begin
      line = File.read(BASE_FILE).strip
      (line && !line.empty?) ? line : DEFAULT_BASE
    rescue
      DEFAULT_BASE
    end
    b = b + "/" unless b.end_with?("/")
    @base = b
  end

  # [main list, the lists the user added...], each a URL ending in a slash.
  # For an app a link names, the official list alone, whatever the user set.
  def load_sources
    return [DEFAULT_BASE] if @link
    list = [base]
    text = begin
      File.exist?(SOURCES_FILE) ? File.read(SOURCES_FILE).to_s : ""
    rescue
      ""
    end
    lines = text.split("\n")
    i = 0
    while i < lines.size
      u = source_url(lines[i])
      i += 1
      list << u if u && !list.include?(u)
    end
    list
  end

  # A line of SOURCES_FILE (or what was typed) as a list URL, or nil when it
  # is not one. The quote would break the line written into .app.toml.
  def source_url(line)
    u = line.to_s.strip
    return nil if u.empty? || u.start_with?("#") || u.include?("\"") || u.include?(" ")
    return nil unless u.start_with?("http://") || u.start_with?("https://")
    u.end_with?("/") ? u : u + "/"
  end

  def save_sources
    extra = @sources[1, @sources.size - 1] || []
    if extra.empty?
      File.delete(SOURCES_FILE) if File.exist?(SOURCES_FILE)
    else
      File.write(SOURCES_FILE, extra.join("\n") + "\n")
    end
    true
  rescue => e
    @note = "cannot write #{SOURCES_FILE}: #{e.message}"
    false
  end

  def read_show_dev
    return false unless File.exist?(DEV_FILE)
    File.read(DEV_FILE).to_s.strip == "1"
  rescue
    false
  end

  # What a row says about the list it came from: nothing for the main list,
  # otherwise the host -- or, for a GitHub raw URL, whose repository it is.
  def source_name(url)
    return "" if url.nil? || url == base
    rest = url
    k = rest.index("://")
    rest = rest[k + 3, rest.length - k - 3].to_s if k
    parts = rest.split("/")
    if parts[0] == "raw.githubusercontent.com" && parts.size > 1
      return parts[1].to_s
    end
    parts[0].to_s
  end

  def main_source?(a)
    a["src"] == base
  end
  # Read every list again, from the first. The lists and the dev setting are
  # read again too: Config may have changed the setting since.
  def start_fetch
    # The pictures kept from the lists read before may be out of date now.
    sweep_pictures
    @sources = load_sources
    @show_dev = read_show_dev
    @apps = []
    @gems = []
    @gem_inst = nil
    @inst = {}
    @fetch_i = 0
    @fetch_errors = []
    @sel = 0
    @scroll = 0
    @note = "fetching the list..."
    @req = FmrbNet.request(@sources[0] + "registry.tsv")
  end

  # The "lists" face: the main list, then the ones added, each with the
  # name its apps are marked with.
  def draw_sources
    y = list_y
    w = area_w
    @gfx.fill_rect(0, y, w, list_h, theme_bg)
    @src_sel = 0 if @src_sel >= @sources.size
    i = 0
    n = rows_visible - url_lines.size
    while i < n && i < @sources.size
      u = @sources[i]
      label = i == 0 ? "main" : source_name(u)
      line = "#{label}: #{u}"[0, row_cols].to_s
      ry = y + i * ROW_H
      @gfx.draw_text(2, ry + 1, i == @src_sel ? ">" : " ", theme_fg, theme_bg)
      @gfx.draw_text(20, ry + 1, line, theme_fg, theme_bg)
      i += 1
    end
    draw_url_lines
    cols = area_w / 6
    note = @note.to_s
    dy = note_y
    @gfx.fill_rect(0, dy, w - resize_corner, 20, theme_bg)
    @gfx.draw_text(2, dy, note[0, cols].to_s, theme_fg, theme_bg)
    rest = note.length > cols ? note[cols, (w - resize_corner - 2) / 6].to_s : ""
    @gfx.draw_text(2, dy + 10, rest, theme_fg, theme_bg)
  end

  # The bar's field shows only the start of what is typed (FmrbUI's field
  # does not scroll sideways), and a list URL is longer than the field on
  # every machine. While it does not fit, the whole of it is written out at
  # the foot of the list, wrapped, so the end -- where the typing is -- shows.
  def url_lines
    text = url_text
    return [] if text.length <= url_room
    cols = (area_w - resize_corner - 4) / 6
    lines = []
    i = 0
    while i < text.length
      lines << text[i, cols].to_s
      i += cols
    end
    lines
  end

  # The bar's field does not scroll sideways, and a URL is longer than it
  # (FmrbUI draws a longer text past the box). So the store scrolls it: the
  # field holds the end of the URL, the part typed last, and what went off
  # its left edge waits in @url_head. The URL is the two together.

  def url_room
    (area_w - BTN_W - BTN_GAP - 4) / 6 - 1
  end

  def url_text
    @url_head + @ui.field_text(:s_url).to_s
  end

  def set_url(text)
    @url_head = ""
    @ui.set_field_text(:s_url, text)
    scroll_url
  end

  # After a key: keep the field's text within the box, taking characters
  # off its left into @url_head, or back from there after a Backspace.
  def scroll_url
    t = @ui.field_text(:s_url).to_s
    room = url_room
    whole = @url_head + t
    whole = whole[0, URL_MAX].to_s if whole.length > URL_MAX
    keep = whole.length > room ? room : whole.length
    head = whole[0, whole.length - keep].to_s
    tail = whole[whole.length - keep, keep].to_s
    return if head == @url_head && tail == t
    @url_head = head
    @ui.set_field_text(:s_url, tail)
  end

  def draw_url_lines
    lines = url_lines
    @url_n = lines.size
    return if lines.empty?
    lines = lines[lines.size - 3, 3] if lines.size > 3
    y = list_y + list_h - lines.size * ROW_H
    @gfx.fill_rect(0, y, area_w, lines.size * ROW_H, theme_bg)
    i = 0
    while i < lines.size
      @gfx.draw_text(2, y + i * ROW_H + 1, lines[i], theme_fg, theme_bg)
      i += 1
    end
  end
  # ---- the lists ----------------------------------------------------------

  def add_source
    u = source_url(url_text)
    if u.nil?
      @note = "a list is a URL: http(s)://.../ (the folder of registry.tsv)"
      return
    end
    if @sources.include?(u)
      @note = "that list is already read"
      return
    end
    @sources << u
    return unless save_sources
    set_url("")
    @src_sel = @sources.size - 1
    refetch_keeping_note("added #{source_name(u)}")
  end

  def remove_source
    if @src_sel == 0
      @note = "the main list stays; Default puts back the official one"
      return
    end
    u = @sources[@src_sel]
    @sources.delete_at(@src_sel)
    return unless save_sources
    @src_sel = 0
    refetch_keeping_note("removed #{source_name(u)}")
  end

  # Main with an empty bar puts the main list's URL on the bar; with a URL on
  # the bar, that URL becomes the main list (BASE_FILE, or none when it is the
  # official one). A list that was among the added ones is not read twice.
  def edit_main
    text = url_text.strip
    if text.empty?
      set_url(base)
      @note = "edit the URL, then Main again to read it as the main list"
      return
    end
    u = source_url(text)
    if u.nil?
      @note = "a list is a URL: http(s)://.../ (the folder of registry.tsv)"
      return
    end
    if u == base
      @note = "that is the main list already"
      return
    end
    begin
      if u == DEFAULT_BASE
        File.delete(BASE_FILE) if File.exist?(BASE_FILE)
      else
        File.write(BASE_FILE, u + "\n")
      end
    rescue => e
      @note = "cannot write #{BASE_FILE}: #{e.message}"
      return
    end
    name = u == DEFAULT_BASE ? "the official list" : source_name(u)
    list = [u]
    i = 1
    while i < @sources.size
      list << @sources[i] unless @sources[i] == u
      i += 1
    end
    @sources = list
    @base = nil
    return unless save_sources
    set_url("")
    @src_sel = 0
    refetch_keeping_note("main: #{name}")
  end

  # The official list alone: the added lists go, and so does BASE_FILE.
  def default_sources
    begin
      File.delete(SOURCES_FILE) if File.exist?(SOURCES_FILE)
      File.delete(BASE_FILE) if File.exist?(BASE_FILE)
    rescue => e
      @note = "cannot reset: #{e.message}"
      return
    end
    @base = nil
    @src_sel = 0
    refetch_keeping_note("back to the official list only")
  end

  # The list of apps follows the lists at once, so going back to Find shows
  # what they hold.
  def refetch_keeping_note(note)
    start_fetch
    @note = note
  end

  # registry.tsv, not registry.json.
  #
  # picoruby's JSON parser took 7.6 SECONDS over the 2.8 KB list on an
  # ESP32-P4 (measured 2026-09-02) -- more than the fetch, the drawing and
  # every picture put together. The same list as tab-separated lines is a
  # split and nothing else. tools/registry.rb in family-mruby-apps writes
  # both from the same data, and this is the one machines read.
  #
  #   1                              the format version, on its own line
  #   A <TAB> id ... thumb_size      one app, fields in a fixed order
  #   F <TAB> path <TAB> size        a file of the app above it
  #   I <TAB> path <TAB> size        a picture of the app above it
  #
  # A line whose first field is not known is skipped, so a later version can
  # add records without breaking this.

  # The list of source i, added after the ones before it. A list that fails
  # is noted and the others still show.
  def load_registry(req, i)
    url = @sources[i]
    unless req.ok?
      fetch_error(i, req.error || "status #{req.status}")
      return
    end
    gems = @gems_ok ? [] : nil
    apps = parse_tsv(req.body.to_s, gems)
    if apps.nil?
      fetch_error(i, "not a list this store understands")
      return
    end
    gems = gems ? gems.compact : []
    if apps.empty? && gems.empty?
      fetch_error(i, "no apps")
      return
    end
    j = 0
    while j < gems.size
      gems[j]["src"] = url
      @gems << gems[j]
      j += 1
    end
    j = 0
    while j < apps.size
      apps[j]["src"] = url
      apps[j]["src_i"] = i
      @apps << apps[j]
      j += 1
    end
    Log.info("appstore: #{apps.size} apps#{gems.empty? ? '' : " and #{gems.size} gems"} from #{url}")
  rescue => e
    fetch_error(i, e.message)
  end

  def fetch_error(i, why)
    name = i == 0 ? "list" : source_name(@sources[i])
    @fetch_errors << "#{name}: #{why}"
    Log.warn("appstore: #{@sources[i]}: #{why}")
  end

  def finish_fetch
    hidden = 0
    unless @show_dev
      i = 0
      while i < @apps.size
        hidden += 1 if @apps[i]["stage"] == "dev"
        i += 1
      end
    end
    note = "#{@apps.size - hidden} apps - #{@env}"
    note = "#{@apps.size - hidden} apps, #{@gems.size} gems - #{@env}" unless @gems.empty?
    note = "#{note} (#{hidden} in dev hidden)" if hidden > 0
    unless @fetch_errors.empty?
      # Nothing came: the failures are the whole story, as with one list.
      note = @apps.empty? ? @fetch_errors.join("; ") : "#{@fetch_errors.join('; ')}; #{note}"
    end
    @note = note if @note.to_s.start_with?("fetching") || @note.to_s.empty?
    Log.info("appstore: #{@apps.size} apps for #{@env}")
  end

  # nil when the version line is missing or is one we do not know.
  # gems, when given, takes the list's gems (FmrbGems.take_record); without
  # it their records are skipped like any other unknown kind.
  def parse_tsv(text, gems = nil)
    lines = text.split("\n")
    return nil if lines.empty?
    return nil unless lines[0].strip == TSV_VERSION
    apps = []
    current = nil
    i = 1
    while i < lines.size
      line = lines[i]
      i += 1
      next if line.nil? || line.empty?
      f = line.split("\t")
      kind = f[0]
      if kind == "A"
        current = {}
        j = 0
        while j < A_FIELDS.size
          current[A_FIELDS[j]] = f[j + 1].to_s
          j += 1
        end
        # The id names a directory under /app/usr, so a list (anyone's, now
        # that lists can be added) cannot be allowed one that leaves it.
        unless app_id?(current["id"])
          Log.warn("appstore: skipped an app with the id #{current['id']}")
          current = nil
          next
        end
        current["env"] = current["env"].split(",")
        current["requires"] = current["requires"].empty? ? [] : current["requires"].split(",")
        current["gems"] = current["gems"].empty? ? [] : current["gems"].split(",")
        current["files"] = []
        current["images"] = []
        current["requires_min"] = []
        apps << current
      elsif kind == "F" && current
        current["files"] << { "path" => f[1].to_s, "size" => f[2].to_i }
      elsif kind == "I" && current
        current["images"] << { "path" => f[1].to_s, "size" => f[2].to_i } if current["images"].size < PIC_MAX_COUNT
      elsif kind == "Q" && current
        current["requires_min"] << { "id" => f[1].to_s, "version" => f[2].to_s }
      elsif gems && (kind == "G" || kind == "H")
        FmrbGems.take_record(f, gems, nil)
      end
    end
    old_list_pictures(apps)
    apps
  end

  # A list from before the I lines names only the thumbnail, <name>.thumb.png,
  # made from the app's picture <name>.png: that one is its picture.
  def old_list_pictures(apps)
    i = 0
    while i < apps.size
      a = apps[i]
      i += 1
      next unless a["images"].empty?
      t = a["thumb_path"].to_s
      next unless t.end_with?(".thumb.png")
      a["images"] << { "path" => t[0, t.length - 10].to_s + ".png", "size" => 0 }
    end
  end

end
