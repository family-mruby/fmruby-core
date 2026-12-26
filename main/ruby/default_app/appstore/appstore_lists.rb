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
    @note = tr("cannot write #{SOURCES_FILE}: #{e.message}", "#{SOURCES_FILE} に書き込めません: #{e.message}")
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
    new_list
    @gem_inst = nil
    forget_installed
    @fetch_i = 0
    @fetch_errors = []
    @partial = false
    @sel = 0
    @scroll = 0
    @note = tr("fetching the list...", "一覧を取得しています...")
    @fetch_note = @note
    @req = request_list(0)
  end

  # An empty list (appstore_file.rb) in place of the one before. An install
  # that is running still reads its files' names from the old one, so that
  # one stays until the install is over (drop_held_list) and the new one
  # takes the other name.
  def new_list
    if @list && @held.nil? && installing?
      @held = @list
    elsif @list
      @list.drop
    end
    path = "/tmp/appstore_#{FmrbApp.pid}"
    path += "_2" if @held && @held.path == path
    @list = AppStoreList.new(path, @gems_ok)
  end

  def installing?
    !@job.nil? || !@gem_job.nil? || !@confirm.nil? || !@after_gems.nil? || !@queue.empty?
  end

  def drop_held_list
    return if @held.nil? || installing?
    @held.drop
    @held = nil
  end

  # List i, its lines going into @list as they arrive
  def request_list(i)
    list = @list
    list.begin_list(i, @sources[i])
    FmrbNet.request(@sources[i] + "registry.tsv") { |piece| list.take(piece) }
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
      label = i == 0 ? tr("main", "メイン") : source_name(u)
      line = fit_text("#{label}: #{u}", row_cols * 6)
      ry = y + i * ROW_H
      @gfx.draw_text(2, ry + 1, i == @src_sel ? ">" : " ", theme_fg, theme_bg)
      put_text(20, ry + 1, line, theme_fg)
      i += 1
    end
    draw_url_lines
    @gfx.fill_rect(0, note_y, w - resize_corner, 20, theme_bg)
    draw_note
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

  def not_url_text
    tr("a list is a URL: http(s)://.../ (the folder of registry.tsv)",
       "一覧は URL で書きます (http(s)://.../)。registry.tsv のあるフォルダです")
  end

  def add_source
    u = source_url(url_text)
    if u.nil?
      @note = not_url_text
      return
    end
    if @sources.include?(u)
      @note = tr("that list is already read", "その一覧はもう入っています")
      return
    end
    @sources << u
    return unless save_sources
    set_url("")
    @src_sel = @sources.size - 1
    refetch_keeping_note(tr("added #{source_name(u)}", "#{source_name(u)} を追加しました"))
  end

  def remove_source
    if @src_sel == 0
      @note = tr("the main list stays; Default puts back the official one",
                 "メインの一覧は削除できません。「既定に戻す」で公式の一覧に戻ります")
      return
    end
    u = @sources[@src_sel]
    @sources.delete_at(@src_sel)
    return unless save_sources
    @src_sel = 0
    refetch_keeping_note(tr("removed #{source_name(u)}", "#{source_name(u)} を削除しました"))
  end

  # Main with an empty bar puts the main list's URL on the bar; with a URL on
  # the bar, that URL becomes the main list (BASE_FILE, or none when it is the
  # official one). A list that was among the added ones is not read twice.
  def edit_main
    text = url_text.strip
    if text.empty?
      set_url(base)
      @note = tr("edit the URL, then Main again to read it as the main list",
                 "URL を直してもう一度「メイン」を押すと、メインの一覧になります")
      return
    end
    u = source_url(text)
    if u.nil?
      @note = not_url_text
      return
    end
    if u == base
      @note = tr("that is the main list already", "すでにメインの一覧です")
      return
    end
    begin
      if u == DEFAULT_BASE
        File.delete(BASE_FILE) if File.exist?(BASE_FILE)
      else
        File.write(BASE_FILE, u + "\n")
      end
    rescue => e
      @note = tr("cannot write #{BASE_FILE}: #{e.message}", "#{BASE_FILE} に書き込めません: #{e.message}")
      return
    end
    name = u == DEFAULT_BASE ? tr("the official list", "公式の一覧") : source_name(u)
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
    refetch_keeping_note(tr("main: #{name}", "メイン: #{name}"))
  end

  # The official list alone: the added lists go, and so does BASE_FILE.
  def default_sources
    begin
      File.delete(SOURCES_FILE) if File.exist?(SOURCES_FILE)
      File.delete(BASE_FILE) if File.exist?(BASE_FILE)
    rescue => e
      @note = tr("cannot reset: #{e.message}", "既定に戻せません: #{e.message}")
      return
    end
    @base = nil
    @src_sel = 0
    refetch_keeping_note(tr("back to the official list only", "公式の一覧だけに戻しました"))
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
  # add records without breaking this. The lines are taken in by AppStoreList
  # (appstore_file.rb).

  # The list of source i has come, after the ones before it. A list that
  # fails is noted and the others still show; of one that was cut short, or
  # that there was no room for, what came shows and the note says so.
  def load_registry(req, i)
    url = @sources[i]
    ok = req.ok?
    why = ok ? nil : (req.error || tr("status #{req.status}", "応答 #{req.status}")).to_s
    @list.end_list(why)
    view_changed
    unless ok || @list.any?
      fetch_error(i, why)
      return
    end
    unless @list.understood?
      fetch_error(i, why || tr("not a list this store understands", "読めない形式の一覧です"))
      return
    end
    apps = @list.new_apps
    gems = @list.new_gems
    if @list.cut
      @partial = true
      fetch_error(i, tr("not all of it is shown (#{@list.cut})", "一部だけ出しています (#{@list.cut})"))
    elsif apps == 0 && gems == 0
      fetch_error(i, tr("no apps", "アプリがありません"))
      return
    end
    Log.info("appstore: #{apps} apps#{gems == 0 ? '' : " and #{gems} gems"} from #{url}")
  rescue => e
    fetch_error(i, e.message)
  end

  def fetch_error(i, why)
    name = i == 0 ? tr("list", "一覧") : source_name(@sources[i])
    @fetch_errors << "#{name}: #{why}"
    Log.warn("appstore: #{@sources[i]}: #{why}")
  end

  def finish_fetch
    hidden = @show_dev ? 0 : @list.hidden
    apps = @list.size
    gems = @list.gem_count
    if ja?
      note = "アプリ #{apps - hidden} 本#{gems > 0 ? "、gem #{gems} 個" : ''} - #{@env}"
      note += " (開発中の #{hidden} 本は隠しています)" if hidden > 0
    else
      note = "#{apps - hidden} apps#{gems > 0 ? ", #{gems} gems" : ''} - #{@env}"
      note += " (#{hidden} in dev hidden)" if hidden > 0
    end
    unless @fetch_errors.empty?
      # Nothing came: the failures are the whole story, as with one list.
      note = apps == 0 ? @fetch_errors.join("; ") : "#{@fetch_errors.join('; ')}; #{note}"
    end
    # In place of "fetching the list...", unless something else was said since
    if @note.equal?(@fetch_note) || @note.to_s.empty?
      @note = note
    elsif @partial
      @note = tr("#{@note}; not all is shown", "#{@note} (一覧の一部だけ出しています)")
    end
    Log.info("appstore: #{apps} apps for #{@env}")
  end

end
