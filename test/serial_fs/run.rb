#!/usr/bin/env ruby
# frozen_string_literal: true

# Host tests of files over serial (doc/archive/serial_fs).
#
#   - The board's side: main/drivers/serial_fs/serial_fs_proto.c as it is,
#     built with gcc into test/serial_fs/device.c, which stands in for the
#     console UART with stdin/stdout and for the storage with a directory.
#   - The PC's side: tools/fmrb_serial_fs.rb, talking to that program through
#     a pty: files both ways (binary, empty, odd names, the secret files),
#     trees, /home backup and restore in the WiFi backup's layout, a backup
#     finished on a second run, the refusals. Then the same over a line that
#     spoils bytes and writes log lines between ours, and a speed that does
#     not get through (both sides must fall back).
#
#   ruby test/serial_fs/run.rb        (or: rake serial_fs:test)

require "tmpdir"
require "pty"
require "io/console"
require "fileutils"
require "json"
require "digest"
require "stringio"

ROOT = File.expand_path("../..", __dir__)
require File.expand_path("tools/fmrb_serial_fs.rb", ROOT)

$failures = 0
$count = 0

def check(name, got, want)
  $count += 1
  return if got == want

  $failures += 1
  puts "FAIL #{name}: got #{got.inspect[0, 200]}, want #{want.inspect[0, 200]}"
end

def raised
  yield
  nil
rescue StandardError => e
  [e.class.name, e.message]
end

def build(dir)
  exe = File.join(dir, "serial_fs_device")
  cmd = ["gcc", "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Wno-unused-parameter", "-Werror",
         "-I#{ROOT}/main/drivers/serial_fs", "-I#{ROOT}/components/fmrb_hal",
         "-I#{ROOT}/components/fmrb_common/include",
         "-o", exe, "#{__dir__}/device.c", "#{ROOT}/main/drivers/serial_fs/serial_fs_proto.c",
         "#{ROOT}/components/fmrb_common/src/fmrb_printf.c"]
  system(*cmd) or abort "gcc failed"
  exe
end

# The board, as a program under a pty; yields a connected FmrbSerialFs.
def with_board(exe, root, env = {})
  master, slave = PTY.open
  slave.raw!
  master.raw!
  pid = spawn({ "SERIAL_FS_ROOT" => root }.merge(env), exe, in: slave, out: slave, err: $stderr)
  slave.close
  port = FmrbSerialPort.new(io: master)
  fs = FmrbSerialFs.new(port)
  yield fs, port
ensure
  master&.close
  if pid
    begin
      Process.kill("TERM", pid)
    rescue Errno::ESRCH
      nil
    end
    Process.wait(pid)
  end
end

def tree(dir)
  Dir.glob("**/*", File::FNM_DOTMATCH, base: dir).reject { |r| File.basename(r).match?(/\A\.\.?\z/) }.sort.map do |r|
    f = File.join(dir, r)
    [r, File.directory?(f) ? :dir : Digest::MD5.file(f).hexdigest]
  end
end

def seed_home(root)
  home = File.join(root, "home")
  FileUtils.mkdir_p(File.join(home, "asterism"))
  FileUtils.mkdir_p(File.join(home, "empty dir"))
  FileUtils.mkdir_p(File.join(home, "apps", "game"))
  File.write(File.join(home, "wifi.toml"), "[[network]]\nssid = \"x\"\npassword = \"not real\"\n")
  File.binwrite(File.join(home, "asterism", "node.tar"), Random.new(1).bytes(70_000))
  File.binwrite(File.join(home, "apps", "game", "main.app.rb"), "puts 1\n" * 3000)
  File.binwrite(File.join(home, "apps", "game", "あ 100%.txt"), "kana")
  File.binwrite(File.join(home, "zero"), "")
  home
end

# ---- which copy of an app a keep_home keeps (KH1) ----

check "version parts as numbers", FmrbAppUsr.version_cmp("0.10.0", "0.9.1"), 1
check "missing part is 0", FmrbAppUsr.version_cmp("1.0", "1.0.0"), 0
check "suffix ignored", FmrbAppUsr.version_cmp("0.3.0-dev", "0.3.0"), 0
check "board newer wins", FmrbAppUsr.board_wins?("0.4.0", "0.3.9"), true
check "equal keeps the image's", FmrbAppUsr.board_wins?("0.3.0", "0.3.0"), false
check "no version on the board keeps the image's", FmrbAppUsr.board_wins?(nil, "0.1.0"), false
check "no version in the image: a versioned board copy wins", FmrbAppUsr.board_wins?("0.1.0", nil), true
check "record by id", FmrbAppUsr.record_name("x", %w[a.app.toml x.app.toml x.app.rb]), "x.app.toml"
check "record otherwise the first", FmrbAppUsr.record_name("x", %w[b.app.toml a.app.toml]), "a.app.toml"
check "version line", FmrbAppUsr.version_in("app_id = \"x\"\n  app_version = \"1.2.3\"\n"), "1.2.3"
check "hidden names", %w[.keep .x.part game].select { |n| FmrbAppUsr.kept_name?(n) }, %w[game]

# The image's apps (S9a): an app the image has at the same app_id and version
# needs no backup.
Dir.mktmpdir("serial_fs_image") do |t|
  { "app/usr/same/same.app.toml" => "app_id = \"same\"\napp_version = \"1.0.0\"\n",
    "app/usr/noid/noid.app.toml" => "app_version = \"0.2.0\"\n",
    "app/usr/nover/nover.app.toml" => "app_id = \"nover\"\n",
    "app/usr/.cut.part/x.app.toml" => "app_version = \"1\"\n",
    "app/usr/bare/readme.txt" => "no record" }.each do |rel, data|
    f = File.join(t, "root", rel)
    FileUtils.mkdir_p(File.dirname(f))
    File.write(f, data)
  end
  recs = FmrbAppUsr.image_records(File.join(t, "root"))
  check "image records", recs, { "same" => { app_id: "same", version: "1.0.0" },
                                 "noid" => { app_id: "noid", version: "0.2.0" },
                                 "nover" => { app_id: "nover", version: nil } }
  json = FmrbAppUsr.write_image_records(File.join(t, "root"), File.join(t, "apps.json"))
  check "image records through a file", FmrbAppUsr.image_records(json), recs
  check "image records: none named", FmrbAppUsr.image_records(nil), nil
  check "image records: a tree without /app/usr", FmrbAppUsr.image_records(t), {}
  same = ->(name, id, ver) { FmrbAppUsr.same_as_image?(name, { app_id: id, version: ver }, recs) }
  check "same id and version: no backup", same.call("same", "same", "1.0.0"), true
  check "same by number: no backup", same.call("same", "same", "1.0"), true
  check "other version: backup", same.call("same", "same", "1.0.1"), false
  check "other app_id: backup", same.call("same", "other", "1.0.0"), false
  check "not in the image: backup", same.call("solo", "solo", "1.0.0"), false
  check "no version in the image: backup", same.call("nover", "nover", "1.0.0"), false
  check "no version on the board: backup", same.call("same", "same", nil), false
  check "no record on the board: backup", FmrbAppUsr.same_as_image?("same", nil, recs), false
  check "record of a folder", FmrbAppUsr.record_of("noid", %w[noid.app.toml], ->(_) { "app_version = \"0.2.0\"\n" }),
        { app_id: "noid", version: "0.2.0" }
end

# The read_flash way (KH2): a backup's app_usr merged into the new storage
# tree on the PC by the same rule.
Dir.mktmpdir("serial_fs_merge") do |t|
  local = File.join(t, "app_usr")
  tree = File.join(t, "root")
  { "game/game.app.toml" => "app_version = \"0.2.0\"\n", "game/game.app.rb" => "new",
    "same/same.app.toml" => "app_version = \"0.1.0\"\n", "solo/solo.app.toml" => "app_version = \"0.1.0\"\n",
    ".cut.part/x" => "half",
    "../root/app/usr/game/game.app.toml" => "app_version = \"0.1.0\"\n", "../root/app/usr/game/old.rb" => "old",
    "../root/app/usr/same/same.app.toml" => "app_version = \"0.1.0\"\n# edited\n",
    "../root/var/cache/launcher_index" => "idx" }.each do |rel, data|
    f = File.expand_path(rel, local)
    FileUtils.mkdir_p(File.dirname(f))
    File.write(f, data)
  end
  m = FmrbAppUsr.merge_tree(local, tree)
  check "merge: newer and missing apps go in", m[:app_restored], %w[game solo]
  check "merge: equal version keeps the image's", m[:app_kept_image], %w[same]
  check "merge: the board's copy replaces the image's folder",
        Dir.children(File.join(tree, "app/usr/game")).sort, %w[game.app.rb game.app.toml]
  check "merge: edited image copy kept", File.read(File.join(tree, "app/usr/same/same.app.toml")).include?("edited"), true
  check "merge: hidden names not merged", File.exist?(File.join(tree, "app/usr/.cut.part")), false
  check "merge: launcher index dropped", File.exist?(File.join(tree, "var/cache/launcher_index")), false
  check "merge: no app_usr, nothing", FmrbAppUsr.merge_tree(File.join(t, "none"), tree)[:app_restored], []
end

# ---- where a backup is filed ----

Dir.mktmpdir("serial_fs_keys") do |keys|
  FmrbSerialHome.send(:remove_const, :KEYS_DIR)
  FmrbSerialHome.const_set(:KEYS_DIR, keys)
  check "dir from mac=", FmrbSerialHome.default_dir({ "board" => "tab5", "host" => "kids", "mac" => "d4e5f6" })
                                       .start_with?("#{keys}/tab5-d4e5f6/home_backup_"), true
  check "dir from the name", FmrbSerialHome.default_dir({ "board" => "narya_v3", "host" => "fmruby-a1b2c3", "mac" => "" })
                                           .start_with?("#{keys}/naryav3-a1b2c3/"), true
  e = raised { FmrbSerialHome.default_dir({ "board" => "tab5", "host" => "fmruby-000000", "mac" => "000000" }) }
  check "no MAC and no known dir: refused", e&.last.to_s.include?("does not know its WiFi MAC"), true
  Dir.mkdir(File.join(keys, "tab5-d4e5f6"))
  check "no MAC, one known dir: that one",
        FmrbSerialHome.default_dir({ "board" => "tab5", "host" => "fmruby", "mac" => "" })
                      .start_with?("#{keys}/tab5-d4e5f6/home_backup_"), true
  Dir.mkdir(File.join(keys, "tab5-112233"))
  e = raised { FmrbSerialHome.default_dir({ "board" => "tab5", "host" => "fmruby", "mac" => "" }) }
  check "no MAC, two known dirs: refused, named", e&.last.to_s.include?("tab5-112233"), true
end

# ---- the codec ----

line = FmrbSerialCodec.crc_line("@fs 12 list /home")
check "crc line form", line.match?(/\A@fs 12 list \/home #\h{8}\n\z/), true
check "crc line checks", FmrbSerialCodec.checked(line.chomp), "@fs 12 list /home"
check "crc line spoiled", FmrbSerialCodec.checked(line.chomp.sub("home", "hume")), nil
name = "/home/a b%c/あい.txt"
check "pct has no space", FmrbSerialCodec.pct(name).include?(" "), false
check "pct round trip", FmrbSerialCodec.unpct(FmrbSerialCodec.pct(name)), name

Dir.mktmpdir("serial_fs") do |tmp|
  exe = build(tmp)

  # ---- a clean line ----
  root = File.join(tmp, "board")
  FileUtils.mkdir_p(root)
  home = seed_home(root)
  with_board(exe, root) do |fs, port|
    info = fs.connect(timeout: 5)
    check "hello board", info["board"], "narya_v3"
    check "hello host", info["host"], "fmruby-a1b2c3"
    check "hello version", info["v"], "1"
    check "status for the backup's name", FmrbSerialHome.default_dir(fs.status).include?("/naryav3-a1b2c3/home_backup_"), true
    check "speed up", fs.speed_up([921_600]), 921_600
    check "speed kept", port.baud, 921_600

    names = fs.list("/home").map { |e| [e["name"], e["dir"]] }.sort
    check "list", names, [["apps", true], ["asterism", true], ["empty dir", true], ["wifi.toml", false], ["zero", false]]
    check "list sizes", fs.list("/home").find { |e| e["name"] == "wifi.toml" }["size"], File.size(File.join(home, "wifi.toml"))

    big = Random.new(2).bytes(200_001)
    fs.put("/home/big.bin", big)
    check "put lands", File.binread(File.join(home, "big.bin")) == big, true
    check "no .part left", File.exist?(File.join(home, "big.bin.part")), false
    check "get back", fs.get("/home/big.bin") == big, true
    check "md5", fs.md5("/home/big.bin"), { "size" => big.bytesize, "md5" => Digest::MD5.hexdigest(big) }
    fs.put("/home/big.bin", "short")
    check "put replaces", File.binread(File.join(home, "big.bin")), "short"
    fs.put("/home/empty.txt", "")
    check "empty put", File.exist?(File.join(home, "empty.txt")) && File.size(File.join(home, "empty.txt")), 0
    check "empty get", fs.get("/home/zero"), "".b
    check "secret read (serial is the owner's)", fs.get("/home/wifi.toml").include?("password"), true
    odd = "/home/apps/game/あ 100%.txt"
    check "odd name get", fs.get(odd), "kana".b
    fs.put("/home/apps/game/い #1.txt", "i")
    check "odd name put", File.binread(File.join(home, "apps", "game", "い #1.txt")), "i"
    check "mkdir", fs.mkdir("/home/new")["existed"], false
    check "mkdir again", fs.mkdir("/home/new")["existed"], true
    fs.del("/home/new")
    check "del dir", File.exist?(File.join(home, "new")), false
    check "del missing", raised { fs.del("/home/nothing") }, ["FmrbSerialFs::DeviceError", "noent"]
    check "get missing", raised { fs.get("/home/nothing") }, ["FmrbSerialFs::DeviceError", "noent"]
    check "dotdot refused", raised { fs.get("/home/../etc/x") }&.first, "FmrbSerialFs::DeviceError"
    check "relative refused", raised { fs.list("home") }&.first, "FmrbSerialFs::DeviceError"
    check "put without parent", raised { fs.put("/home/no/such/f", "x") }&.first, "FmrbSerialFs::DeviceError"
    check "df", fs.df("/")["total"], 8 * 1024 * 1024
    fs.del("/home/big.bin")
    fs.del("/home/empty.txt")
    fs.del("/home/apps/game/い #1.txt")

    pulled = File.join(tmp, "pulled")
    fs.pull_tree("/home/apps", pulled, false)
    check "pull", tree(pulled), tree(File.join(home, "apps"))
    fs.push_tree(pulled, "/home/apps2", false)
    check "push", tree(File.join(home, "apps2")), tree(File.join(home, "apps"))
    FileUtils.rm_rf(File.join(home, "apps2"))

    # /home backup, restore onto an emptied /home, and a second backup run.
    before = tree(home)
    bdir = File.join(tmp, "backup")
    r = FmrbSerialHome.new(fs, ->(_) {}).backup(bdir)
    check "backup counts", [r[:files], r[:dirs], r[:copied]], [5, 4, 5]
    check "backup tree", tree(File.join(bdir, "home")), before
    m = JSON.parse(File.read(File.join(bdir, "manifest.json")))
    check "manifest complete", [m["complete"], m["board"], m["host"], m["via"]], [true, "narya_v3", "fmruby-a1b2c3", "serial"]
    check "manifest entries", m["entries"].size, 9
    check "backup modes", [File.stat(bdir).mode & 0o777, File.stat(File.join(bdir, "home", "wifi.toml")).mode & 0o777], [0o700, 0o600]
    r2 = FmrbSerialHome.new(fs, ->(_) {}).backup(bdir)
    check "second run keeps", [r2[:copied], r2[:kept]], [0, 5]
    FileUtils.rm_rf(home)
    Dir.mkdir(home)
    File.write(File.join(home, "new_on_board.txt"), "left alone")
    r3 = FmrbSerialHome.new(fs, ->(_) {}).restore(bdir, false)
    check "restore sent", r3[:sent], 5
    check "restore extra listed", r3[:extra], ["/home/new_on_board.txt"]
    File.delete(File.join(home, "new_on_board.txt"))
    check "restore tree", tree(home), before
    r4 = FmrbSerialHome.new(fs, ->(_) {}).restore(bdir, false)
    check "restore again sends nothing", [r4[:sent], r4[:same]], [0, 5]
    check "a backup without app_usr restores no app", [r4[:app_restored], r4[:app_kept_image]], [[], []]

    # /app/usr beside /home (KH1): kept in dir/app_usr, the hidden names left
    # out; written back app by app over a new image's /app/usr.
    usr = File.join(root, "app", "usr")
    app = lambda do |name, version, files|
      d = File.join(usr, name)
      FileUtils.mkdir_p(d)
      File.write(File.join(d, "#{name}.app.toml"), "app_id = \"#{name}\"\napp_version = \"#{version}\"\n")
      files.each do |f, body|
        FileUtils.mkdir_p(File.dirname(File.join(d, f)))
        File.binwrite(File.join(d, f), body)
      end
    end
    app.call("game_a", "0.10.0", { "game_a.app.rb" => "puts :a2\n", "data/map.bin" => Random.new(5).bytes(9000) })
    app.call("game_b", "1.0.0", { "game_b.app.rb" => "puts :b_board\n" })
    app.call("game_c", "0.1.0", { "game_c.app.rb" => "puts :c\n" })
    FileUtils.mkdir_p(File.join(usr, ".game_e.part"))
    File.write(File.join(usr, ".game_e.part", "half.rb"), "x")
    File.write(File.join(usr, ".keep"), "")
    board_apps = { "game_a" => tree(File.join(usr, "game_a")), "game_c" => tree(File.join(usr, "game_c")) }
    adir = File.join(tmp, "backup_apps")
    ra = FmrbSerialHome.new(fs, ->(_) {}).backup(adir)
    check "apps backed up", [ra[:app_names], ra[:app_files]], [%w[game_a game_b game_c], 7]
    check "hidden names not kept", Dir.children(File.join(adir, "app_usr")).sort, %w[game_a game_b game_c]
    check "apps in the manifest",
          JSON.parse(File.read(File.join(adir, "manifest.json")))["entries"].count { |e| e["path"].start_with?("/app/usr/") }, 11
    # With the image's apps (S9a): game_b at the same id and version is not
    # copied, game_a (another version) and game_c (another app_id) are.
    image = { "game_a" => { app_id: "game_a", version: "0.9.1" }, "game_b" => { app_id: "game_b", version: "1.0.0" },
              "game_c" => { app_id: "other", version: "0.1.0" } }
    idir = File.join(tmp, "backup_apps_image")
    ri = FmrbSerialHome.new(fs, ->(_) {}).backup(idir, image: image)
    check "image's same app not backed up", [ri[:app_names], ri[:app_same], ri[:app_files]],
          [%w[game_a game_c], %w[game_b], 5]
    check "image's same app not in app_usr", Dir.children(File.join(idir, "app_usr")).sort, %w[game_a game_c]
    check "image's same app in the manifest",
          JSON.parse(File.read(File.join(idir, "manifest.json")))["app_same_as_image"], %w[game_b]
    # The new image: game_a older (with a file the board's copy has not),
    # game_b the same version with other contents, game_d only in the image,
    # no game_c; the launcher's index from its first boot.
    FileUtils.rm_rf(usr)
    app.call("game_a", "0.9.1", { "game_a.app.rb" => "puts :a1\n", "old.rb" => "stale\n" })
    app.call("game_b", "1.0.0", { "game_b.app.rb" => "puts :b_image\n" })
    app.call("game_d", "2.0.0", { "game_d.app.rb" => "puts :d\n" })
    image_b = tree(File.join(usr, "game_b"))
    image_d = tree(File.join(usr, "game_d"))
    FileUtils.mkdir_p(File.join(root, "var", "cache"))
    File.write(File.join(root, "var", "cache", "launcher_index"), "1\ten\n")
    rr = FmrbSerialHome.new(fs, ->(_) {}).restore(adir, false)
    check "apps restored / image kept", [rr[:app_restored], rr[:app_kept_image]], [%w[game_a game_c], %w[game_b]]
    check "newer board copy replaces the image's, its stale file gone", tree(File.join(usr, "game_a")), board_apps["game_a"]
    check "missing app written", tree(File.join(usr, "game_c")), board_apps["game_c"]
    check "same version keeps the image's", tree(File.join(usr, "game_b")), image_b
    check "image-only app untouched", tree(File.join(usr, "game_d")), image_d
    check "launcher index dropped", File.exist?(File.join(root, "var", "cache", "launcher_index")), false
    check "app lines", FmrbAppUsr.restore_lines(rr).size, 2
    rr2 = FmrbSerialHome.new(fs, ->(_) {}).restore(adir, false)
    check "apps again send nothing", rr2[:app_sent], 0
    FileUtils.rm_rf(usr)
    fs.bye
    check "baud back after bye", port.baud, 115_200
  end

  # ---- the answer to a wclose is lost: the file is there all the same ----
  root_wc = File.join(tmp, "board_wclose")
  FileUtils.mkdir_p(root_wc)
  home_wc = seed_home(root_wc)
  with_board(exe, root_wc) do |fs, port|
    fs.connect(timeout: 10)
    closes = 0
    port.define_singleton_method(:write) do |out|
      closes += 1 if out.include?(" wclose ")
      super(out)
    end
    lost = false
    after = nil
    fs.define_singleton_method(:wait_status) do |*a|
      fields = super(*a)
      next fields if closes.zero? || lost

      lost = true
      after&.call
      nil
    end
    fs.put("/home/lost.txt", "landed")
    check "lost wclose answer: asked again", closes, 2
    check "lost wclose answer: the file", File.binread(File.join(home_wc, "lost.txt")), "landed"
    closes = 0
    lost = false
    after = -> { File.binwrite(File.join(home_wc, "lost.txt"), "another") }
    check "lost wclose answer, not our file", raised { fs.put("/home/lost.txt", "landed") }&.last, "state no wopen"
  end

  # ---- a line that spoils bytes, with log lines between ours ----
  root2 = File.join(tmp, "board2")
  FileUtils.mkdir_p(root2)
  home2 = seed_home(root2)
  with_board(exe, root2, "SERIAL_FS_NOISE" => "7") do |fs, _port|
    fs.connect(timeout: 10)
    big = Random.new(3).bytes(150_000)
    fs.put("/home/noisy.bin", big)
    check "noisy put", File.binread(File.join(home2, "noisy.bin")) == big, true
    check "noisy get", fs.get("/home/noisy.bin") == big, true
    before = tree(home2)
    bdir = File.join(tmp, "backup2")
    FmrbSerialHome.new(fs, ->(_) {}).backup(bdir)
    check "noisy backup", tree(File.join(bdir, "home")), before
    FileUtils.rm_rf(home2)
    Dir.mkdir(home2)
    FmrbSerialHome.new(fs, ->(_) {}).restore(bdir, false)
    check "noisy restore", tree(home2), before
  end

  # ---- a speed that does not get through ----
  root3 = File.join(tmp, "board3")
  FileUtils.mkdir_p(root3)
  home3 = seed_home(root3)
  with_board(exe, root3, "SERIAL_FS_BAD" => "921600") do |fs, port|
    fs.connect(timeout: 5)
    check "falls back to the next speed", fs.speed_up([921_600, 460_800]), 460_800
    check "port at that speed", port.baud, 460_800
    check "works after the fall back", fs.get("/home/wifi.toml"), File.binread(File.join(home3, "wifi.toml"))
  end

  # ---- a faster speed that goes bad in the middle of a session ----
  root5 = File.join(tmp, "board5")
  FileUtils.mkdir_p(root5)
  home5 = seed_home(root5)
  with_board(exe, root5, "SERIAL_FS_BAD" => "921600", "SERIAL_FS_BAD_AFTER" => "1000") do |fs, port|
    fs.connect(timeout: 5)
    check "fast at first", fs.speed_up([921_600]), 921_600
    sleep 1.2
    data = Random.new(5).bytes(20_000)
    fs.put("/home/late.bin", data)
    check "carried on at 115200", port.baud, 115_200
    check "the put landed", File.binread(File.join(home5, "late.bin")) == data, true
  end

  # ---- a USB-Serial-JTAG line: no speed ----
  root6 = File.join(tmp, "board6")
  FileUtils.mkdir_p(root6)
  home6 = seed_home(root6)
  with_board(exe, root6, "SERIAL_FS_USB" => "1") do |fs, port|
    info = fs.connect(timeout: 5)
    check "usb: hello says no speed, a small chunk", [info["baud"], info["line"], info["chunk"]], ["0", "usb", "2048"]
    check "usb: no speed asked for", [fs.speed_up, port.baud], [115_200, 115_200]
    check "usb: a baud command is refused",
          raised { fs.send(:request, "baud", 921_600) }&.last.to_s.start_with?("unsupported"), true
    data = Random.new(6).bytes(30_000)
    fs.put("/home/usb.bin", data)
    check "usb: files move", [File.binread(File.join(home6, "usb.bin")) == data, fs.get("/home/usb.bin") == data],
          [true, true]
  end

  # ---- settling: a board still printing its boot ----
  master, slave = PTY.open
  slave.raw!
  feeder = Thread.new do
    8.times { slave.write("I (1) boot: busy\r\n"); sleep 0.1 }
  rescue IOError, Errno::EIO
    nil
  end
  fs = FmrbSerialFs.new(FmrbSerialPort.new(io: master))
  t = Process.clock_gettime(Process::CLOCK_MONOTONIC)
  fs.settle(10)
  dt = Process.clock_gettime(Process::CLOCK_MONOTONIC) - t
  check "settle waits for 2 s of quiet", dt > 2.5 && dt < 4.5, true
  feeder.join
  master.close
  slave.close

  # ---- the command line, and no board ----
  root4 = File.join(tmp, "board4")
  FileUtils.mkdir_p(root4)
  seed_home(root4)
  with_board(exe, root4) do |_fs, port|
    out = StringIO.new
    $stdout = out
    code = FmrbSerialCli.run(["--baud", "115200", "md5", "/home/zero"], port: port)
    $stdout = STDOUT
    check "cli md5", [code, out.string.strip], [0, "d41d8cd98f00b204e9800998ecf8427e  0  /home/zero"]
    cli = lambda do |*argv|
      o = StringIO.new
      $stdout = o
      c = FmrbSerialCli.run(["--baud", "115200", *argv], port: port)
      $stdout = STDOUT
      [c, o.string]
    end
    bdir = File.join(tmp, "backup4")
    check "cli backup", cli.call("backup", bdir).first, 0
    code, text = cli.call("restore", bdir)
    check "cli restore reboots", [code, text.include?("rebooting the board so it reads the restored /home")], [0, true]
    code, text = cli.call("restore", bdir, "--no-reboot")
    check "cli restore --no-reboot says so", [code, text.include?("not rebooting (--no-reboot)")], [0, true]
  end
  # An option given twice is refused before the port is touched (the retry
  # of keep_home_serial once passed --settle twice and the second one was
  # taken for the command).
  err = StringIO.new
  $stderr = err
  twice = begin
    FmrbSerialCli.run(["--settle", "30", "--settle", "40", "restore", "x"], port: :unused)
    nil
  rescue SystemExit => e
    e.status
  ensure
    $stderr = STDERR
  end
  check "cli refuses an option given twice", [twice, err.string.include?("--settle is given twice")], [1, true]
  master, slave = PTY.open
  slave.raw!
  fs = FmrbSerialFs.new(FmrbSerialPort.new(io: master))
  e = raised { fs.connect(timeout: 1) }
  check "no board", e&.first, "FmrbSerialFs::NoBoard"
  check "no board: says the port was silent", e&.last.to_s.include?("silent"), true
  master.close
  slave.close

  # A board in a boot loop (an app that fails its checksum): the tool says so.
  master, slave = PTY.open
  slave.raw!
  feeder = Thread.new do
    6.times do
      slave.write("ESP-ROM:esp32s3-20210327\r\nI (94) esp_image: segment 0\r\n" \
                  "E (1144) esp_image: Checksum failed. Calculated 0x49 read 0x3d\r\n")
      sleep 0.2
    end
  rescue IOError, Errno::EIO
    nil
  end
  fs = FmrbSerialFs.new(FmrbSerialPort.new(io: master))
  e = raised { fs.connect(timeout: 1.5) }
  check "boot loop is named", e&.last.to_s.match?(/restarted \d+ times.*Checksum failed/), true
  feeder.join
  master.close
  slave.close

  # A real tty path: the speed is set, then DTR/RTS are lowered, after the
  # first stty and after every change of speed (a pty has no modem lines, so
  # the lowering is only recorded here).
  order = []
  rec = Module.new do
    define_method(:lower_lines) { order << [:lower, baud] }
  end
  FmrbSerialPort.prepend(rec)
  master, slave = PTY.open
  port = FmrbSerialPort.new(path: slave.path)
  port.set_baud(921_600)
  check "lines lowered after each stty", order, [[:lower, 115_200], [:lower, 921_600]]
  port.close
  master.close
  slave.close
end

puts "serial_fs: #{$count - $failures}/#{$count} passed"
exit($failures.zero? ? 0 : 1)
