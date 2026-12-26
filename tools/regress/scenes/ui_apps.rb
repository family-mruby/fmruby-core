# frozen_string_literal: true
#
# The mruby apps that use FmrbUI: their main screens with the widgets
# (label, button, toggle, stepper, enum, scrollbar), each in English and
# in Japanese where the app has both, and deliberately long texts (file
# and song names, task names, app names) where FmrbUI will start to fit
# them in app_refactor R6.

require "digest"

module UiScenes
  LONG_LOG = "[W] services: tts: the answer from the server did not come within the time limit, giving up after three tries"

  module_function

  def log_lines
    lines = []
    40.times do |i|
      lines << case i % 4
               when 0 then "[I] kernel: app #{i} spawned (pid #{i + 3})"
               when 1 then "[D] gfx: frame #{i} took #{i % 7} ms"
               when 2 then i == 10 ? LONG_LOG : "[W] wifi: rssi -#{60 + i} dBm"
               else "[E] app: something failed at step #{i}"
               end
    end
    lines
  end

  # The registry the store reads (tools/registry.rb in family-mruby-apps).
  def registry
    rows = ["1"]
    apps = [
      ["clock", "1.2.0", "Clock", "時計", "A clock with an alarm", "目覚まし付きの時計", "tool"],
      ["a_rather_long_app_identifier", "10.20.30", "An application with a very long name indeed",
       "とても長い名前のアプリケーションです本当に", "A description that goes on and on past the edge of the window",
       "Window の端を越えてずっと続く説明文がここに入ります", "game"],
      ["tetris", "0.9.1", "Blocks", "ブロック", "Falling blocks", "落ちものパズル", "game"]
    ]
    apps.each do |a|
      # thumb_path and thumb_size are empty since the store shows no
      # thumbnail (doc/store_pictures); the pictures are I lines.
      rows << (["A"] + a + ["author-a", "retro,modern,web", "200", "150", "100", "120", "0" * 64, "apps/#{a[0]}/",
                            "", ""]).join("\t")
      rows << ["F", "#{a[0]}.app.rb", "1234"].join("\t")
      rows << ["F", "#{a[0]}.app.toml", "120"].join("\t")
      rows << ["I", "#{a[0]}.png", "100"].join("\t")
      rows << ["I", "#{a[0]}_2.png", "100"].join("\t") if a[0] == "clock"
    end
    rows.join("\n") + "\n"
  end

  # A PNG header is all the stand-in reads of a picture (its size).
  def png(w, h) = "\x89PNG\r\n\x1a\n".b + [13].pack("N") + "IHDR" + [w, h].pack("NN") + "\x08\x02\x00\x00\x00".b

  # A copy of a shipped file under another (long) name.
  def copy_as(s, from, to)
    s.seed(to, File.binread(File.join(Regress::CORE, "flash", from)))
  end
end

Regress.app "logviewer", "main/ruby/default_app/logviewer.app.rb" do
  window w: 300, h: 200, name: "LogViewer", resizable: true   # fmrb_app_spawner.c

  scene "tail" do |s|
    s.env.extra[:log] = UiScenes.log_lines
    s.start
    s.update
  end

  scene "wrap_and_level" do |s|
    s.env.extra[:log] = UiScenes.log_lines
    s.start
    s.key "w"
    x0 = s.ivar(:@gfx).origin_x
    y0 = s.ivar(:@gfx).origin_y
    s.click(x0 + 6, y0 + 4)
    s.update
    s.wheel(1)
    s.update
  end
end

Regress.app "monitor", "main/ruby/default_app/monitor.app.rb" do
  window w: 240, h: 200, name: "Monitor"

  def self.nav(s, right)
    x = s.ivar(:@content_x) + s.ox
    w = s.ivar(:@content_w)
    s.click(right ? x + w - 3 : x + 3, s.ivar(:@nav_y) + s.oy + 3)
  end

  scene "pages" do |s|
    s.start
    s.run(2000)
    3.times do
      nav(s, true)
      s.run(1000)
    end
  end

  # Page 3 with the runtime up and one wasm app (its two lines), then with
  # the runtime ended.
  scene "wasm" do |s|
    s.env.extra[:ps] = [
      { id: 0, pid: 0, name: "kernel", state: 2, type: 0, vm_type: 3, mem_used: 0, mem_total: 0 },
      { id: 5, pid: 5, name: "tour", state: 2, type: 2, vm_type: 5, mem_used: 200 * 1024,
        mem_total: 1024 * 1024 }
    ]
    s.env.extra[:wasm] = { running: 1, apps: 1, modules: 1, natives: 124, pool_total: 256 * 1024,
                           pool_used: 30_000, pool_high: 41_000, traps: 0 }
    s.env.extra[:wasm_apps] = { 5 => { pages: 2, max_pages: 14, binary_size: 12_345, hook_us: 120,
                                       hook_max_us: 3_100, calls: 523 } }
    s.start
    nav(s, true)
    nav(s, true)
    s.update
    s.env.extra[:wasm] = { running: 0, apps: 0, modules: 0, natives: 124, pool_total: 256 * 1024,
                           pool_used: 0, pool_high: 41_000, traps: 1 }
    s.env.extra[:wasm_apps] = {}
    s.update
  end

  scene "tasks_stop" do |s|
    s.start
    s.update
    nav(s, false)
    s.update
    s.tap(:kill0)
    s.update
    s.tap(:kill0)
    s.control({ "cmd" => "kill_result", "pid" => 4, "ok" => true, "info" => "a_rather_long_application_name" })
    s.update
  end
end

Regress.app "appstore", "main/ruby/default_app/appstore.app.rb" do
  window w: 280, h: 190, name: "App Store", resizable: true   # fmrb_app_spawner.c

  def self.web(s)
    base = "https://raw.githubusercontent.com/family-mruby/family-mruby-apps/main/"
    s.env.extra[:http] = { "#{base}registry.tsv" => UiScenes.registry }
    # A picture larger than any store window (shrunk to fit) and one that
    # fits (shown as it is).
    s.env.extra[:http]["#{base}apps/clock/clock.png"] = UiScenes.png(640, 360)
    s.env.extra[:http]["#{base}apps/clock/clock_2.png"] = UiScenes.png(120, 60)
  end

  # Nothing is fetched but the list: the pictures wait for Space.
  scene "find" do |s|
    web(s)
    s.start
    s.update(2)
  end

  scene "find_long", lang: "ja" do |s|
    web(s)
    s.start
    s.update(2)
    s.key :down
    s.update(2)
  end

  # Space opens the selected app's pictures, right turns to the second, Esc
  # closes. On Retro Space does nothing (no pictures there).
  scene "pictures" do |s|
    web(s)
    s.start
    s.update(2)
    s.key :space
    s.update(2)
    s.key :right
    s.update(2)
    s.key :esc
    s.update
  end

  scene "installed_and_offline" do |s|
    s.start
    s.update
    # The Installed tab (FmrbUI#tabs): the second tab, after Find's 36 px
    # and a 2 px gap
    s.click(s.ox + 70, s.oy + 8)
    s.update
  end

  # ---- installing into directories (doc/appstore_dirs) ----
  # Retro only: the files are the same on every profile, and Retro asks for
  # no pictures, so the records hold the install and nothing else.

  retro = ->(t) { t.family == "retro" }

  # v2 of an app with files in directories, over v1 (which has a file v2
  # does not): v2 replaces it whole, and removing it takes the directories.
  scene "install_dirs", on: retro do |s|
    StoreDirs.setup(s, StoreDirs::FILES)
    StoreDirs.seed_v1(s)
    s.start
    s.update
    s.tap(:b_go)
    s.update(14)
    StoreDirs.show(s)
    s.tap(:b_del)
    s.update
    StoreDirs.show(s)
  end

  # The digest does not match: v1 stays as it was, nothing staged is left.
  scene "install_bad_digest", on: retro do |s|
    StoreDirs.setup(s, StoreDirs::FILES, digest: "0" * 64)
    StoreDirs.seed_v1(s)
    s.start
    s.update
    s.tap(:b_go)
    s.update(14)
    StoreDirs.show(s)
  end

  # A file of the app cannot be fetched (the third): the same.
  scene "install_fetch_fails", on: retro do |s|
    StoreDirs.setup(s, StoreDirs::FILES, missing: "assets/maps/b.txt")
    StoreDirs.seed_v1(s)
    s.start
    s.update
    s.tap(:b_go)
    s.update(14)
    StoreDirs.show(s)
  end

  # The files are written as they arrive (doc/store_stream_ja), so these stop
  # with a part of one on the disk: v1 stays as it was and nothing staged is
  # left. The server's file ends early, is longer than the list says, and the
  # disk fills up on the way.
  def self.install_over_v1(s)
    StoreDirs.seed_v1(s)
    s.start
    s.update(2) # two lists in install_large_file
    s.tap(:b_go)
    s.update(14)
    StoreDirs.show(s)
  end

  scene "install_cut_short", on: retro do |s|
    StoreDirs.setup(s, StoreDirs::BIG)
    s.env.extra[:http][StoreDirs::BIG_URL] = [StoreDirs::BIG_BODY[0, 12_000], "the connection closed 18000 bytes early"]
    install_over_v1(s)
  end

  scene "install_too_long", on: retro do |s|
    StoreDirs.setup(s, StoreDirs::BIG)
    s.env.extra[:http][StoreDirs::BIG_URL] = StoreDirs::BIG_BODY * 3
    install_over_v1(s)
  end

  scene "install_no_room", on: retro do |s|
    StoreDirs.setup(s, StoreDirs::BIG)
    StoreDirs.disk_of(10_000)
    install_over_v1(s)
  end

  # What is written is what was sent, for a file of many pieces and an empty
  # one; the .app.toml gets its two additions after the digest was taken (an
  # app of an added list that wants a large pool).
  scene "install_large_file", on: retro do |s|
    StoreDirs.setup(s, StoreDirs::BIG, base: "https://example.org/apps/", heap: 900)
    s.env.extra[:http]["#{StoreDirs::BASE}registry.tsv"] = "1\n"
    s.seed("/home/appstore_sources.txt", "https://example.org/apps/\n")
    install_over_v1(s)
    StoreDirs::BIG.each do |n, b|
      got = File.binread("/app/usr/deep/#{n}")
      s.mark("#{n}: #{got == b.b ? 'as sent' : (got.start_with?(b.b) ? "as sent, and #{got[b.bytesize..].inspect}" : 'DIFFERS')}")
    end
  end

  # ---- gems (doc/rack_server N4) ----
  # On one Modern screen: two gems, the second needing the first.

  modern = ->(t) { t.family == "modern" && t.screen == [426, 240] }

  scene "gem_install", on: modern do |s|
    StoreDirs.setup_gems(s)
    s.start
    s.update
    s.app.select(2)
    s.tap(:b_go)
    s.update(4)
    StoreDirs.show(s, "/home/lib/ruby/gems")
    s.click(s.ox + 70, s.oy + 8)
    s.update
    s.tap(:b_del)
    s.update
    s.key :enter
    s.update
    StoreDirs.show(s, "/home/lib/ruby/gems")
  end

  # The file ends early each time it is asked for: nothing is left of it.
  scene "gem_cut_short", on: modern do |s|
    StoreDirs.setup_gems(s)
    url = "#{StoreDirs::BASE}gems/two-1.0.0/lib/two.rb"
    s.env.extra[:http][url] = [s.env.extra[:http][url][0, 5000], "the connection closed 1000 bytes early"]
    s.start
    s.update
    s.app.select(2)
    s.tap(:b_go)
    s.update(24)
    StoreDirs.show(s, "/home/lib/ruby/gems")
  end

  # A picture larger than the store takes: said so, and not kept half
  scene "picture_too_large", on: modern do |s|
    web(s)
    s.env.extra[:http]["#{StoreDirs::BASE}apps/clock/clock.png"] = UiScenes.png(640, 360) + "x" * 100_000
    s.start
    s.update
    s.key :space
    s.update(2)
    s.mark("kept: #{Dir.children('/cache/app/appstore').join(', ')}")
  end

  # Removing an app another installed app needs (its .app.toml's
  # app_requires) asks first, through FmrbAppDeps, which the launcher's
  # Delete shares (doc/archive/launcher_curation L2b). No keeps both.
  scene "remove_asks_dependents", on: retro do |s|
    StoreDirs.setup(s, StoreDirs::FILES)
    StoreDirs.seed_v1(s)
    s.seed("/app/usr/user/user.app.toml", "app_id = \"user\"\napp_version = \"1.0.0\"\napp_requires = [\"deep\"]\n")
    s.seed("/app/usr/user/user.app.rb", "# needs deep\n")
    s.start
    s.update
    s.tap(:b_del)
    s.update
    s.key :esc
    s.update
    StoreDirs.show(s)
  end

  # An app that needs deep 2.0.0 or newer (its Q line) over deep 1.0.0:
  # the details say deep is updated too, and Install puts deep 2.0.0 in
  # before the app (doc/app_requires_version).
  scene "install_updates_dep", on: retro do |s|
    StoreDirs.setup_user(s, "2.0.0")
    StoreDirs.seed_v1(s)
    s.start
    s.update
    s.key :down
    s.update
    s.tap(:b_go)
    s.update(20)
    StoreDirs.show(s)
  end

  # The same app needing deep 3.0.0, which the list does not have: nothing
  # is installed and the note says why.
  # Files that come in while a confirm is open draw nothing over it.
  scene "install_under_confirm", on: retro do |s|
    StoreDirs.setup(s, StoreDirs::FILES)
    StoreDirs.seed_v1(s)
    s.start
    s.update
    s.tap(:b_go)
    s.update(4)
    s.app.open_confirm(s.app.current, ["User"])
    s.app.draw_screen
    s.update(4)
    s.key :esc
    s.update(8)
  end

  scene "install_dep_too_old", on: retro do |s|
    StoreDirs.setup_user(s, "3.0.0")
    StoreDirs.seed_v1(s)
    s.start
    s.update
    s.key :down
    s.update
    s.tap(:b_go)
    s.update(4)
    StoreDirs.show(s)
  end

  # The same app in /app/usr and on the SD card (installed while the card
  # was out): the row is marked +SD and the details say "also on SD"; Remove
  # SD asks, and Yes takes the card's copy only (doc/rack_server N12).
  scene "remove_sd_copy", on: retro do |s|
    StoreDirs.setup(s, StoreDirs::FILES)
    StoreDirs.seed_v1(s)
    s.seed("/mnt/sd/app/usr/deep/deep.app.toml", StoreDirs::TOML.sub("2.0.0", "0.9.0"))
    s.seed("/mnt/sd/app/usr/deep/deep.app.rb", "# on the card\n")
    s.start
    s.update
    s.tap(:b_sd_del)
    s.update
    s.key :enter
    s.update
    StoreDirs.show(s)
    sd = StoreDirs.walk("/mnt/sd/app/usr")
    s.mark("sd: #{sd.empty? ? '(empty)' : sd.join(', ')}")
  end

  # What an install cut short leaves: a staging directory goes, a retired
  # app whose place is empty goes back, one whose place is taken goes, and
  # the transfer app's part file is not the store's to touch.
  scene "leftovers", on: retro do |s|
    s.seed("/app/usr/.deep.part/assets/a.txt", "half")
    s.seed("/app/usr/.keep.old/keep.app.toml", "app_version = \"1.0.0\"\n")
    s.seed("/app/usr/.gone.old/gone.app.toml", "app_version = \"0.1.0\"\n")
    s.seed("/app/usr/gone/gone.app.toml", "app_version = \"0.2.0\"\n")
    s.seed("/app/usr/.sent.app.part", "the transfer app's")
    s.start
    s.update
    StoreDirs.show(s)
  end

  # ---- a list too long, or cut short (doc/retro_store_fix) ----

  # The network drops half way: the apps that came whole are shown, not the
  # one the cut went through, and the note says it is not all.
  scene "list_cut_short", on: retro do |s|
    StoreDirs.setup_user(s, "2.0.0")
    http = s.env.extra[:http]
    url = "#{StoreDirs::BASE}registry.tsv"
    http[url] = [http[url][0, http[url].index("F\tuser.app.rb")], "the connection closed 60 bytes early"]
    s.start
    s.update
    s.tap(:b_go)
    s.update(14)
    StoreDirs.show(s)
  end

  # More than the store may keep of /tmp: what fits is shown, the end of it
  # can be reached, and the note says it is not all.
  scene "list_no_room", on: retro do |s|
    row = ["", "1.0.0", "", "", "d" * 400, "", "tool", "author-a", "retro", "", "", "", "", "0" * 64, "apps/x/", "", ""]
    tsv = "1\n" + (1..900).map { |i| "A\tapp_#{i}\t#{row[1]}\tApp #{i}\t#{row[3..].join("\t")}\nF\tx.app.rb\t1\n" }.join
    s.env.extra[:http] = { "#{StoreDirs::BASE}registry.tsv" => tsv }
    s.start
    s.update
    StoreDirs.to_row(s, 2000)
    s.key :down
    s.update
    s.mark("rows: #{s.app.row_count}")
  end

  # Reload while an install runs: the install goes on to its end with the
  # list it started from.
  scene "reload_in_install", on: retro do |s|
    StoreDirs.setup(s, StoreDirs::FILES)
    s.start
    s.update
    s.tap(:b_go)
    s.update(3)
    s.app.start_fetch
    s.app.start_fetch
    s.env.extra[:http]["#{StoreDirs::BASE}registry.tsv"] = "1\n"
    s.app.start_fetch
    s.update(14)
    StoreDirs.show(s)
    s.mark("the list it started from: #{File.exist?("/tmp/appstore_#{FmrbApp.pid}") ? 'there' : 'gone'}")
  end

  # ---- in Japanese (doc/store_stream_ja) ----
  # Every screen and most of the notes, on the narrowest screen that has the
  # store and on Modern's. find_long has the list and the Installed tab is in
  # ja_remove.

  narrow = ->(t) { t.family == "retro" || (t.family == "modern" && t.screen == [426, 240]) }

  # The dependency's update in the details, the files as they come, the note
  # at the end; then the failures, one install after the other.
  scene "ja_install", lang: "ja", on: narrow do |s|
    StoreDirs.setup_user(s, "2.0.0")
    StoreDirs.seed_v1(s)
    s.start
    s.update
    s.key :down
    s.tap(:b_go)
    s.update(20)
    StoreDirs.show(s)
    s.key :up
    http = s.env.extra[:http]
    a = "#{StoreDirs::BASE}apps/deep/assets/a.txt"
    [["a" * 100, "the connection closed 200 bytes early"], "b" * 300, nil].each do |body|
      http[a] = body
      s.tap(:b_go)
      s.update(14)
      s.mark("note: #{s.ivar(:@note)}")
    end
  end

  # Installed: Remove of an app another one uses (asks, No, then Yes), the
  # copy on the card, and an empty tab.
  scene "ja_remove", lang: "ja", on: narrow do |s|
    StoreDirs.setup(s, StoreDirs::FILES)
    StoreDirs.seed_v1(s)
    s.seed("/app/usr/user/user.app.toml", "app_id = \"user\"\napp_version = \"1.0.0\"\napp_requires = [\"deep\"]\n")
    s.seed("/mnt/sd/app/usr/deep/deep.app.toml", StoreDirs::TOML)
    FmrbApp.define_singleton_method(:free_bytes) { |_p| 4_000_000 }
    s.start
    s.update
    s.app.set_face(:installed)
    s.app.draw_screen
    s.tap(:b_sd_del)
    s.key :esc
    s.tap(:b_sd_del)
    s.key :enter
    s.tap(:b_del)
    s.key :esc
    s.tap(:b_del)
    s.key :enter
    s.app.set_face(:installed)
    s.app.draw_screen
  end

  # The card chosen for an app that is not marked for it: the place, the
  # confirm, No; then the reasons a selected app cannot go in.
  scene "ja_place", lang: "ja", on: narrow do |s|
    StoreDirs.setup(s, StoreDirs::FILES)
    FmrbApp.define_singleton_method(:free_bytes) { |_p| 4_000_000 }
    s.seed("/mnt/sd/keep", "")
    head = "1\n"
    row = ["", "1.0.0", "", "", "An app", "アプリの説明", "media", "author-a", "", "", "", "", "", "0" * 64, "apps/x/",
           "", "", "", "", "", "", ""]
    [{}, { 21 => "1" }, { 8 => "mini" }, { 9 => "900" }, { 10 => "900" }, { 11 => "9000" }, { 18 => "99.0" },
     { 17 => "nothing" }, { 19 => "dev" }].each_with_index do |h, i|
      f = row.dup
      f[0] = "app_#{i}"
      f[2] = "App #{i}"
      h.each { |k, v| f[k] = v }
      head += "A\t#{f.join("\t")}\nF\tx.app.rb\t1\n"
    end
    s.env.extra[:http]["#{StoreDirs::BASE}registry.tsv"] = head
    s.seed("/home/appstore_show_dev.txt", "1")
    s.start
    s.update
    s.tap(:b_go)
    s.key :esc
    s.key :down
    s.click(s.ox + s.app.area_w - 20, s.oy + s.app.act_y + 5)
    7.times { s.key :down }
    s.tap(:b_go)
  end

  # The Lists tab: its buttons one after the other, and what they say.
  scene "ja_lists", lang: "ja", on: narrow do |s|
    StoreDirs.setup(s, StoreDirs::FILES)
    s.env.extra[:http]["https://example.org/apps/registry.tsv"] = "2\n"
    s.start
    s.update
    s.app.set_face(:sources)
    s.app.draw_screen
    s.tap(:s_del)
    s.tap(:s_add)
    s.tap(:s_main)
    s.tap(:s_main)
    s.app.set_url("https://example.org/apps/")
    s.tap(:s_add)
    s.update(2)
    s.app.set_url("https://example.org/apps/")
    s.tap(:s_add)
    s.click(s.ox + 40, s.oy + s.app.list_y + 14)
    s.tap(:s_del)
    s.update
    s.tap(:s_def)
    s.update
    s.app.set_face(:find)
    s.app.draw_screen
  end

  # The gems' rows, details, Install, Installed and Remove, then an app that
  # names them (its confirm).
  scene "ja_gems", lang: "ja", on: modern do |s|
    StoreDirs.setup_gems(s)
    s.env.extra[:http]["#{StoreDirs::BASE}registry.tsv"] +=
      (["A", "web", "1.0.0", "Web", "", "An app of gems", "", "tool", "author-a", "", "", "", "", "", "0" * 64,
        "apps/web/", "", "", "", "", "", "one,two", ""].join("\t") + "\nF\tweb.app.rb\t1\n")
    s.start
    s.update
    s.app.select(3)
    s.tap(:b_go)
    s.update(4)
    s.app.set_face(:installed)
    s.app.draw_screen
    s.tap(:b_del)
    s.key :enter
    s.app.set_face(:find)
    s.app.draw_screen
    s.app.select(1)
    s.tap(:b_go)
    s.key :esc
    s.tap(:b_go)
    s.key :enter
    s.update(4)
  end

  scene "ja_pictures", lang: "ja", on: modern do |s|
    web(s)
    s.env.extra[:http].delete("#{StoreDirs::BASE}apps/clock/clock_2.png")
    s.start
    s.update
    s.key :space
    s.update
    s.key :right
    s.update
    s.key :esc
  end

  # ---- an app named by a link (the browser's ?app=<id>, appstore_link.rb) ----
  # On the browser's screen only, with BOARD saying it is the browser.

  web_screen = ->(t) { t.family == "modern" && t.screen == [426, 240] }

  def self.link(s, id)
    FmrbConst.send(:remove_const, :BOARD)
    FmrbConst.const_set(:BOARD, "wasm")
    s.seed("/var/cache/appstore_link", id)
  end

  def self.link_file(s) = s.mark("link file: #{File.exist?('/var/cache/appstore_link') ? 'there' : 'gone'}")

  # Nothing installed: the list, the files one by one, the start; the store
  # closes at the kernel's answer. An added list with the same id is not read.
  scene "link_install", on: web_screen do |s|
    StoreDirs.setup(s, StoreDirs::FILES)
    s.seed("/home/appstore_sources.txt", "https://example.org/apps/\n")
    link(s, "deep")
    s.start
    link_file(s)
    s.update(14)
    StoreDirs.show(s)
    s.control({ "cmd" => "spawn_result", "app" => "/app/usr/deep/deep.app.rb", "pid" => 5 })
    s.mark("running: #{s.app.running?}")
  end

  # An older version is here: it is updated, then started. In Japanese.
  scene "link_update", lang: "ja", on: web_screen do |s|
    StoreDirs.setup(s, StoreDirs::FILES)
    StoreDirs.seed_v1(s)
    link(s, "deep")
    s.start
    s.update(14)
    StoreDirs.show(s)
  end

  # The version of the list is here: started at once, nothing fetched but
  # the list. The same without the list.
  scene "link_kept", on: web_screen do |s|
    StoreDirs.setup(s, StoreDirs::FILES)
    StoreDirs.seed_v1(s)
    s.seed("/app/usr/deep/deep.app.toml", StoreDirs::TOML)
    link(s, "deep")
    s.start
    s.update(2)
  end

  scene "link_kept_offline", on: web_screen do |s|
    StoreDirs.seed_v1(s)
    link(s, "deep")
    s.start
    s.update(2)
  end

  # No list and not here: the reason, and the way to the ordinary store.
  scene "link_offline", lang: "ja", on: web_screen do |s|
    link(s, "deep")
    s.start
    s.update(2)
    s.tap(:l_store)
    s.update(2)
  end

  scene "link_unknown", on: web_screen do |s|
    StoreDirs.setup(s, StoreDirs::FILES)
    link(s, "no_such_app")
    s.start
    s.update(2)
  end

  # A file does not come: what was here stays.
  scene "link_fetch_fails", lang: "ja", on: web_screen do |s|
    StoreDirs.setup(s, StoreDirs::FILES, missing: "assets/maps/b.txt")
    StoreDirs.seed_v1(s)
    link(s, "deep")
    s.start
    s.update(14)
    StoreDirs.show(s)
  end
end

# The registry and the files of one app, "deep", whose files sit in
# directories, and the stand-in digest the store checks them with.
module StoreDirs
  BASE = "https://raw.githubusercontent.com/family-mruby/family-mruby-apps/main/"
  TOML = "app_id = \"deep\"\napp_version = \"2.0.0\"\napp_screen_name = \"Deep\"\n"
  FILES = [
    ["deep.app.toml", TOML],
    ["deep.app.rb", "class DeepApp < FmrbApp\nend\n"],
    ["assets/a.txt", "a" * 300],
    ["assets/maps/b.txt", "b" * 200],
    ["assets/maps/c.txt", "c"]
  ].freeze
  # The same with a file of many pieces and an empty one
  BIG_BODY = (1..6000).map { |i| format("%04d\n", i) }.join
  BIG = [FILES[0], ["assets/big.txt", BIG_BODY], ["assets/empty.txt", ""], FILES[1]].freeze
  BIG_URL = "#{BASE}apps/deep/assets/big.txt"

  module_function

  # The board's storage with room for n more bytes: a write past it fails,
  # as the firmware's does.
  def disk_of(n)
    left = n
    File.singleton_class.prepend(Module.new do
      define_method(:open) do |p, mode = "r", *rest, **kw, &blk|
        f = super(p, mode, *rest, **kw, &blk)
        if p.to_s.start_with?("/app/usr/") && mode == "w"
          f.define_singleton_method(:write) do |x|
            left -= x.bytesize
            raise "write failed" if left < 0
            super(x)
          end
        end
        f
      end
    end)
  end

  # tools/registry.rb's digest: each file framed by its name and length.
  def digest(files)
    d = Digest::SHA256.new
    files.each { |n, body| d << n << "\n" << body.bytesize.to_s << "\n" << body }
    d.hexdigest
  end

  def setup(s, files, digest: nil, missing: nil, base: BASE, heap: "")
    sum = digest || digest(files)
    row = ["A", "deep", "2.0.0", "Deep", "", "An app in directories", "", "tool", "author-a", "retro,modern,web",
           "", "", heap, "", sum, "apps/deep/", "", ""]
    tsv = "1\n#{row.join("\t")}\n" + files.map { |n, b| "F\t#{n}\t#{b.bytesize}\n" }.join
    http = { "#{base}registry.tsv" => tsv }
    files.each { |n, b| http["#{base}apps/deep/#{n}"] = b unless n == missing }
    s.env.extra[:http] = http
    define_digest
  end

  # An app and two gems, one needing the other, on a machine with room.
  def setup_gems(s)
    setup(s, FILES)
    http = s.env.extra[:http]
    [["one", ""], ["two", "one"]].each do |n, needs|
      files = [["lib/#{n}.rb", "# #{n}\n" * 1000], ["gem.json", "{\n  \"needs\": [#{needs.empty? ? '' : "\"#{needs}\""}]\n}\n"]]
      http["#{BASE}registry.tsv"] += "G\t#{n}\t1.0.0\tMIT\t#{needs}\tgems/#{n}-1.0.0/\t\t\t\n" +
                                     files.map { |p, b| "H\t#{p}\t#{b.bytesize}\t#{Digest::SHA256.hexdigest(b)}\n" }.join
      files.each { |p, b| http["#{BASE}gems/#{n}-1.0.0/#{p}"] = b }
    end
    FmrbApp.define_singleton_method(:free_bytes) { |p| p.to_s.start_with?("/mnt/sd") ? 0 : 4_000_000 }
  end

  def define_digest
    # The board's MbedTLS::Digest, over Ruby's: the store's own check runs.
    unless Object.const_defined?(:MbedTLS)
      Object.const_set(:MbedTLS, Module.new)
      MbedTLS.const_set(:Digest, Class.new do
        def initialize(_kind) = @d = ::Digest::SHA256.new
        def update(x) = @d.update(x)
        def finish = @d.digest
      end)
    end
  end

  # deep (FILES) and "user", which requires deep with min as its lowest
  # version (a Q line after its other lines).
  # The selection straight to row n (or the last), without the rows between
  def to_row(s, n)
    last = s.app.row_count - 2
    s.app.instance_variable_set(:@sel, n > last ? last : n)
    s.app.instance_variable_set(:@scroll, n > last ? last : n)
    s.app.draw_screen
  end

  def setup_user(s, min)
    setup(s, FILES)
    toml = "app_id = \"user\"\napp_version = \"1.0.0\"\napp_requires = [\"deep\"]\n" \
           "app_requires_min = { deep = \"#{min}\" }\n"
    files = [["user.app.toml", toml], ["user.app.rb", "class UserApp < FmrbApp\nend\n"]]
    row = ["A", "user", "1.0.0", "User", "", "An app that needs deep", "", "game", "author-a", "retro,modern,web",
           "", "", "", "", digest(files), "apps/user/", "", "", "deep"]
    http = s.env.extra[:http]
    http["#{BASE}registry.tsv"] += "#{row.join("\t")}\n" + files.map { |n, b| "F\t#{n}\t#{b.bytesize}\n" }.join +
                                   "Q\tdeep\t#{min}\n"
    files.each { |n, b| http["#{BASE}apps/user/#{n}"] = b }
  end

  def seed_v1(s)
    s.seed("/app/usr/deep/deep.app.toml", TOML.sub("2.0.0", "1.0.0"))
    s.seed("/app/usr/deep/deep.app.rb", "# v1\n")
    s.seed("/app/usr/deep/assets/a.txt", "v1")
    s.seed("/app/usr/deep/assets/only_in_v1.txt", "v1")
  end

  # Every file under dir with its size, and the note.
  def show(s, dir = "/app/usr")
    s.mark("note: #{s.ivar(:@note)}")
    walk(dir).each { |line| s.mark(line) }
  end

  def walk(dir, rel = "")
    return ["(no #{dir})"] unless Dir.exist?(dir)
    Dir.children(dir).sort.flat_map do |n|
      path = "#{dir}/#{n}"
      if Dir.exist?(path)
        ["#{rel}#{n}/"] + walk(path, "#{rel}#{n}/")
      else
        ["#{rel}#{n} #{File.size(path)}"]
      end
    end
  end
end

Regress.app "nsf_player", "flash/app/tool/nsf_player.app.rb" do
  scene "list" do |s|
    s.start
    s.update
  end

  scene "long_names" do |s|
    UiScenes.copy_as(s, "usr/share/sounds/nsf/encounter.nsf",
                     "/usr/share/sounds/nsf/an_extremely_long_file_name_for_a_chiptune_album.nsf")
    UiScenes.copy_as(s, "usr/share/sounds/nsf/test.nsf", "/usr/share/sounds/nsf/zz_とても長い日本語のファイル名の曲.nsf")
    s.start
    s.key :down
    s.update
    s.tap(:play)
    s.update
    s.tap(:track, at: :right)
    s.update
  end

  # doc/nsf_player_v2. The audio side's answers (FmrbAudio#nsf_status) are put
  # in env.extra[:nsf_status]: it has taken no play yet when the app opens.

  # A song ends by itself and the player moves on through the folder (the
  # default range): after_the_rain.nsf has one track, so encounter.nsf is next.
  scene "advance" do |s|
    s.env.extra[:nsf_status] = { state: 0, reason: 0, track: 0, laps: 0, gen: 0, period: 0, frames: 0 }
    s.start
    s.key :enter
    s.env.extra[:nsf_status] = { state: 1, reason: 0, track: 0, laps: 0, gen: 1, period: 0, frames: 60 }
    s.run(1000)
    s.env.extra[:nsf_status] = { state: 3, reason: 2, track: 0, laps: 2, gen: 1, period: 3600, frames: 7500 }
    s.run(1000)
  end

  # Playing one file, select another and press Play: the old song is stopped
  # and the new one plays (the ">" mark and Stop follow it).
  scene "switch" do |s|
    s.start
    s.key :enter
    s.key :down
    s.update
    s.tap(:play)
    s.update
  end

  # The folder comes from the file dialog (any file in it), and the folder and
  # the repeat range are remembered in /home/nsf_player.toml.
  scene "folder" do |s|
    UiScenes.copy_as(s, "usr/share/sounds/nsf/test.nsf", "/home/music/b.nsf")
    UiScenes.copy_as(s, "usr/share/sounds/nsf/encounter.nsf", "/home/music/a.nsf")
    s.start
    s.tap(:repeat)
    s.tap(:folder)
    s.control({ "cmd" => "file_selected", "path" => "/home/music/b.nsf", "mode" => "open" })
    s.update
  end

  scene "remembered" do |s|
    UiScenes.copy_as(s, "usr/share/sounds/nsf/test.nsf", "/home/music/b.nsf")
    s.seed("/home/nsf_player.toml", "dir = \"/home/music\"\nrepeat = \"one\"\n")
    s.start
    s.update
  end
end

Regress.app "smf_player", "flash/app/tool/smf_player.app.rb" do
  gems(*Regress::Helpers::MIDI_GEMS)
  prelude { |_s| Regress::Helpers.midi_serial }

  scene "list" do |s|
    s.start
    s.update
  end

  scene "playing", lang: "ja" do |s|
    UiScenes.copy_as(s, "usr/share/sounds/midi/scale.mid",
                     "/usr/share/sounds/midi/a_very_long_name_of_a_standard_midi_file_song.mid")
    s.start
    s.key :enter
    s.run(600)
    s.tap(:tempo, at: :right)
    s.tap(:out)
    s.update
    s.tap(:inst_mode)
    s.tap(:inst_up)
    s.update
  end
end

Regress.app "midi_apu", "flash/app/demo/midi_apu.app.rb" do
  gems(*Regress::Helpers::MIDI_GEMS)
  prelude { |_s| Regress::Helpers.midi_serial }

  scene "modes" do |s|
    s.start
    s.update
    %i[chord drums bgm fast out].each do |id|
      s.tap(id)
      s.run(300)
    end
  end

  scene "smf" do |s|
    s.start
    s.tap(:smf)
    s.run(800)
  end
end

Regress.app "kamon", "flash/app/demo/kamon.app.rb" do
  scene "start", lang: "ja" do |s|
    s.start
    s.update
  end

  scene "change" do |s|
    s.start
    s.tap(:m_hana)
    s.tap(:c_ring)
    s.tap(:count, at: :right)
    s.tap(:size, at: :left)
    s.tap(:invert)
    s.update
  end
end

Regress.app "picorabbit", "flash/app/tool/picorabbit.app.rb" do
  gems "picoruby-fmrb-picorabbit"

  scene "menu" do |s|
    s.start
    s.update
  end

  scene "menu_long_names" do |s|
    s.seed("/home/slides/a_presentation_with_a_really_long_file_name_that_goes_on.md", "# Title\n\nbody\n")
    s.seed("/home/slides/日本語のとても長い名前の発表資料です.md", "# 題\n\n本文\n")
    s.start
    s.update
  end

  scene "present" do |s|
    s.start
    s.key :down
    s.key :enter
    s.update
    s.key :space
    s.update
    s.key :right
    s.update
    s.key "i"
    s.update
  end
end

# The mruby tour's pages after 10 (only this tour has them): left from page 1
# is page 14, Pub/Sub, then 13 to 11 (P5 pixels, P5 shapes, Japanese).
Regress.app "mruby_tour", "flash/app/mruby/tour.app.rb" do
  scene "extra_pages" do |s|
    s.start
    s.update
    s.key :left
    s.key "p"
    s.update(2)
    3.times do
      s.key :left
      s.update(2)
    end
  end
end
