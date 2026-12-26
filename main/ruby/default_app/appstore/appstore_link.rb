# An app named by a link: the browser page's ?app=<id> starts the store with
# the id in LINK_FILE (wasm/web/main.js). The store then shows this screen in
# place of its lists, puts the app in from the official list when it is
# missing or older, opens it and closes itself. Browser only: on a board
# nothing here runs.
#
# The installing is the store's own (start_install and what follows it);
# this part decides, watches and shows.
#
# A part of AppStoreApp (appstore.app.rb), read before it.
class AppStoreApp < FmrbApp
  # Not in /tmp, which the machine empties at boot, after the page wrote.
  # Nothing under /var persists in the browser.
  LINK_FILE = "/var/cache/appstore_link"
  # How long the kernel may take to say the app was started
  LINK_START_MS = 5000
  LINK_BTN_W = 116

  # The id the page left, once: the file goes as it is read. nil without one.
  def take_link
    return nil unless @env == "web" && File.exist?(LINK_FILE)
    id = File.read(LINK_FILE).to_s.strip
    File.delete(LINK_FILE)
    app_id?(id) ? { id: id, at: 0 } : nil
  rescue => e
    Log.warn("appstore: link: #{e.message}")
    nil
  end

  # ---- the steps ----------------------------------------------------------
  #
  # @link: id, app (its row of the official list), at (0 the list, 1 the
  # files, 2 starting), kept (the installed copy is opened as it is), since
  # (when the start was asked for), why and detail (it failed).

  # From on_update, after the fetches and the install had their turn.
  def step_link
    l = @link
    return if l[:why]
    case l[:at]
    when 0
      link_decide unless @req
    when 1
      return if @job || @gem_job || @confirm
      last = @installed[@installed.size - 1]
      if last && last.equal?(l[:app])
        link_open
      else
        link_fail("The app could not be installed.", "アプリを入れられませんでした。", @note)
      end
    when 2
      # The desktop's error dialog says why; this is the way on from here.
      if Machine.board_millis - l[:since] > LINK_START_MS
        link_fail("The app could not be started.", "アプリを起動できませんでした。", "")
      end
    end
  end

  def link_decide
    l = @link
    id = l[:id]
    a = app_by_id(id)
    l[:app] = a
    have = link_script(id, app_dir(id)) ? installed_info(id) : nil
    # Opened as it is: no list to compare with, the same version or a newer
    # one, or a copy from another list, which that list updates.
    if have && (a.nil? || have[1] != DEFAULT_BASE || version_cmp(have[0], a["version"].to_s) >= 0)
      l[:kept] = true
      return link_open
    end
    if a.nil? && !@fetch_errors.empty?
      return link_fail("The list of apps could not be read.", "アプリの一覧を取得できませんでした。", @fetch_errors[0])
    end
    l[:at] = 1
    return link_fail("The official App Store has no such app.", "公式の App Store にないアプリです。", "") if a.nil?
    unless link_listed_script?(a)
      return link_fail("This is not something that opens.", "起動するアプリではありません。", "")
    end
    why = blocked_reason(a)
    return link_fail("This app does not run here.", "この環境では動かないアプリです。", why) if why
    @installed = []
    start_install(a)
    draw_screen
  end

  def link_open
    l = @link
    script = link_script(l[:id], app_dir(l[:id]))
    return link_fail("The app has no program.", "アプリのプログラムがありません。", "") unless script
    l[:at] = 2
    l[:since] = Machine.board_millis
    draw_screen
    send_message(FmrbConst::PROC_ID_KERNEL, FmrbConst::MSG_TYPE_APP_CONTROL,
                 { "cmd" => "spawn", "app_name" => script })
  end

  # The kernel started it: the desktop shows "starting" from here until the
  # app's window is up, so the store can go.
  def on_control(msg)
    stop if @link && msg["cmd"] == "spawn_result"
  end

  def link_fail(en, ja, detail)
    @link[:why] = tr(en, ja)
    @link[:detail] = detail.to_s
    Log.warn("appstore: link #{@link[:id]}: #{en} #{detail}")
    @ui.set_visible(:l_store, true)
    draw_screen
  end

  # The path of the installed app's program, or nil.
  def link_script(id, dir)
    exts = link_exts
    i = 0
    while i < exts.size
      path = "#{dir}/#{id}.app.#{exts[i]}"
      return path if File.exist?(path)
      i += 1
    end
    nil
  end

  # Whether the files of a have a program (a pack of stamps has none).
  def link_listed_script?(a)
    exts = link_exts
    head = "#{a['id']}.app."
    pos = a["list"].body_at(a["at"])
    while (r = a["list"].next_line(70, pos)) # F
      p = r[0][1].to_s
      pos = r[1]
      return true if p.start_with?(head) && exts.include?(p[head.length, p.length - head.length])
    end
    false
  end

  # The launcher's (launcher.rb, SCRIPT_EXTS)
  def link_exts
    ["rb", "lua", "bas", "py", "wasm"]
  end

  # ---- the screen ---------------------------------------------------------

  # Its one button and the confirm's two (an app that uses gems asks).
  def build_link_ui
    @ui.button(:l_store, 4, area_h - BAR_H - 3, LINK_BTN_W, BAR_H, tr("Open App Store", "App Store を開く"))
    @ui.set_visible(:l_store, !@link[:why].nil?)
    build_confirm_buttons
  end

  def link_event(ev)
    go = @ui.handle(ev) == :l_store
    go = true if @link[:why] && ev[:type] == :key_down && ev[:scancode] == FmrbConst::KEY_ENTER
    leave_link if go
  end

  # To the ordinary store.
  def leave_link
    @link = nil
    detach_ui(@ui)
    @ui = FmrbUI.new(self)
    build_ui
    start_fetch
    draw_screen
  end

  def draw_link
    l = @link
    a = l[:app]
    link_text(4, 3, tr("Opening an app from a link", "リンクのアプリを開きます"), theme_fg)
    link_text(4, 14, tr("From the official App Store", "公式の App Store から取得します"), theme_border)
    link_text(4, 29, a ? "#{name_ja(a) || a['name']} v#{a['version']}" : l[:id], theme_fg)
    @gfx.draw_line(0, 40, area_w - 1, 40, theme_border)
    link_line(46, 0, tr("Get the list of apps", "アプリの一覧を取得"))
    link_line(59, 1, link_files_text)
    draw_link_bar(20, 71, area_w - 28, 7)
    link_line(83, 2, tr("Start the app", "アプリを起動"))
    if l[:why]
      link_text(4, 97, l[:why], theme_fg)
      link_text(4, 108, l[:detail], theme_border)
    end
    # The confirm goes over the picture and the buttons over both.
    draw_confirm if @confirm
    @ui.invalidate_all
    @ui.paint
  end

  # One more file is in: the files' step and its bar. The bar only grows
  # here; another app's files start with the whole screen.
  def draw_link_progress
    @gfx.fill_rect(20, 59, area_w - 24, 8, theme_bg)
    link_text(20, 59, link_files_text, theme_fg)
    draw_link_bar(20, 71, area_w - 28, 7)
  end

  def link_text(x, y, text, color)
    @gfx.draw_text(x, y, fit_text(text, area_w - x - 4), color, theme_bg, mixed: true)
  end

  # A step: a full dot when done, an arrow while it runs, a cross where it
  # stopped, a ring while it waits.
  def link_line(y, n, text)
    at = @link[:at]
    if n < at
      @gfx.fill_circle(9, y + 4, 3, theme_fg)
    elsif n > at
      @gfx.draw_circle(9, y + 4, 3, theme_border)
    else
      @gfx.draw_text(7, y + 1, @link[:why] ? "x" : ">", theme_fg, theme_bg)
    end
    link_text(20, y, text, n > at ? theme_border : theme_fg)
  end

  # What the files' step says: n/m, with the name of an app the linked one
  # needs while that one comes in.
  def link_files_text
    return tr("Already here, nothing to get", "取得済み") if @link[:kept]
    head = tr("Get the files", "ファイルを取得")
    job = @job
    return "#{head} (#{tr('gems', 'gem')})" if @gem_job
    return head unless job
    text = "#{head} #{job[:idx] + 1}/#{job[:count]}"
    text = "#{text} (#{name_ja(job[:app]) || job[:app]['name']})" unless job[:app].equal?(@link[:app])
    text
  end

  def draw_link_bar(x, y, w, h)
    @gfx.draw_rect(x, y, w, h, theme_border)
    fill = 0
    if @link[:at] == 2
      fill = w - 2
    elsif @job
      fill = (w - 2) * @job[:idx] / @job[:count]
    end
    @gfx.fill_rect(x + 1, y + 1, fill, h - 2, FmrbConst::THEME_HIGHLIGHT) if fill > 0
  end
end
