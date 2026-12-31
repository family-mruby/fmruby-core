# rakelib/wasm.rake
# WebAssembly target: the FreeRTOS Emscripten port and its proof of concept.
#
# Independent of idf.py and of build:linux / build:esp32 -- everything it
# touches lives under wasm/, and it configures its own CMake through emcmake.
# Plan and phase breakdown: doc/wasm/.

require "set"

WASM_DIR = File.expand_path("wasm", ROOT_DIR)
WASM_MRUBY_BUILD = "family-mruby-wasm"
# FMRB_WASM_BUILD_DIR moves the firmware's build elsewhere (a build of the
# same commit beside the one a page has open, to compare the two).
WASM_BUILD_DIR = ENV["FMRB_WASM_BUILD_DIR"].to_s.empty? ? File.join(WASM_DIR, "build")
                                                         : File.expand_path(ENV["FMRB_WASM_BUILD_DIR"], ROOT_DIR)
WASM_CMAKE_ARGS_BASE = "-DCMAKE_BUILD_TYPE=Release"

# FMRB_WEB_DEV=1 makes a trial studio: the page and the OS version it shows
# say "dev <short commit of this checkout>" (FMRB_OS_VERSION itself does not
# change, so the version checks of the editor and the play page still pass).
# wasm:site and wasm:deploy, the published builds, turn it off.
def wasm_dev_mark
  return "" unless ENV["FMRB_WEB_DEV"] == "1"
  sha = `git -C #{ROOT_DIR} rev-parse --short=8 HEAD 2>/dev/null`.strip
  abort "FMRB_WEB_DEV=1: no git commit in #{ROOT_DIR}" if sha.empty?
  sha
end

# Passed on every configure (the mark is a cached CMake variable, and an empty
# value is what turns it off again).
def wasm_cmake_args
  "#{WASM_CMAKE_ARGS_BASE} -DFMRB_OS_BUILD_MARK=#{wasm_dev_mark}"
end

# Pinned so the numbers in doc/wasm/report/p1.md stay reproducible. Newer
# toolchains are likely fine; when one is adopted, re-run rake wasm:poc five
# times (the port's races show up as flakiness, not as build errors) and update
# these.
WASM_EMSDK_TESTED = "emcc 6.0.6 (ce75e06884093bcefb86a6b8fd56a5d62a4cc245)"
WASM_NODE_TESTED = "v22.23.1"

def wasm_emcmake!
  emcmake = ENV["EMCMAKE"] || "emcmake"
  unless system("which #{emcmake} > /dev/null 2>&1")
    abort "#{emcmake} not found. Run `source ~/emsdk/emsdk_env.sh` in this shell first " \
          "(tested with #{WASM_EMSDK_TESTED})."
  end
  emcmake
end

def wasm_node!
  node = ENV["NODE"] || "node"
  unless system("which #{node} > /dev/null 2>&1")
    abort "#{node} not found (tested with #{WASM_NODE_TESTED})."
  end
  node
end

namespace :wasm do
  desc "Build the wasm FreeRTOS port and its proof of concept (emscripten)"
  task :build do
    emcmake = wasm_emcmake!
    sh "#{emcmake} cmake -S #{WASM_DIR} -B #{WASM_BUILD_DIR} #{wasm_cmake_args}"
    sh "cmake --build #{WASM_BUILD_DIR} -j#{ENV['JOBS'] || 4} --target poc freertos_hosted"
  end

  # LovyanGFX is shared with the native build (rakelib/hosted.rake); the
  # name stays because the docs and habits say wasm:setup.
  desc "Fetch + patch LovyanGFX for the wasm display (same as hosted:m5gfx)"
  task :setup => "hosted:m5gfx"

  # "^setup" is the ROOT setup task (a bare :setup here would resolve to
  # wasm:setup, which is the M5GFX fetch). Both are wanted, and the root one
  # for the same reason the docker builds depend on it: the gem sources the
  # wasm build compiles are the COPIES under components/picoruby-esp32/picoruby,
  # and root setup is what refreshes them from lib/gems. Without it an edit under
  # lib/gems builds green and changes nothing.
  desc "Cross-build libmruby with emcc (host emsdk; run before wasm:core)"
  task :mruby => ["^setup", :setup] do
    wasm_emcmake! # same env check: emcc has to be on PATH
    picoruby = File.expand_path("components/picoruby-esp32/picoruby", ROOT_DIR)
    config = File.expand_path("lib/upstream/family_mruby_wasm.rb", ROOT_DIR)
    # No allocf.o to drop any more: picoruby-mruby leaves allocf.c out of
    # libmruby when PICORB_ALLOC_ESTALLOC is defined (family_mruby_wasm.rb
    # defines it), so wasm-ld sees one mrb_basic_alloc_func only.
    sh "cd #{picoruby} && MRUBY_CONFIG=#{config} rake"
  end

  # The browser build compiles the mruby apps from their PRE-GENERATED
  # bytecode (main/ruby/**/mrb/*.c), which the ESP-IDF / Linux CMake
  # builds do not make (theirs are in <build>/ruby_mrb). Editing an app's Ruby and building for wasm
  # alone therefore linked yesterday's bytecode without a word -- an hour went
  # into a shell command that "did not exist" because of it. This runs the two
  # commands that CMake step runs, for whatever is older than its sources.
  # The bytecode the hosted builds cannot make themselves, and the libmruby
  # check before it (rakelib/hosted.rake says why both bit).
  desc "Regenerate stale mruby app/kernel bytecode (the wasm build cannot)"
  task :mrb do
    hosted_regen_mrb!("wasm:mrb", WASM_MRUBY_BUILD, "wasm:mruby")
  end

  desc "Build the core firmware for wasm (doc/wasm/ P4a; needs wasm:mruby once)"
  task :core => ["^setup", :setup, :mrb] do
    # The Spinel programs, into gen/hosted (shared with the native program).
    spinel_gen!("hosted")
    emcmake = wasm_emcmake!
    sh "#{emcmake} cmake -S #{WASM_DIR} -B #{WASM_BUILD_DIR} #{wasm_cmake_args}"
    sh "cmake --build #{WASM_BUILD_DIR} -j#{ENV['JOBS'] || 4} --target core"
  end

  # The smallest Zenoh client in a page (doc/ruby_asterism, B1): zenoh-pico
  # over the WebSocket link of wasm/zenoh/, no Family mruby. Takes the
  # zenoh-pico core out of libmruby (the picoruby-asterism-zenoh gem), so it
  # needs wasm:mruby first. Page: wasm/zenoh/probe/index.html.
  desc "Build the Zenoh probe page (zenoh-pico over WebSocket, needs wasm:mruby)"
  task :zenoh_probe do
    emcmake = wasm_emcmake!
    sh "#{emcmake} cmake -S #{WASM_DIR} -B #{WASM_BUILD_DIR} #{wasm_cmake_args}"
    sh "cmake --build #{WASM_BUILD_DIR} -j#{ENV['JOBS'] || 4} --target zenoh_probe"
  end

  desc "Stage the distributable flash tree for the browser bundle (tracked files only)"
  task :webflash do
    staging = File.join(WASM_BUILD_DIR, "webflash")
    rm_rf staging
    mkdir_p staging
    # Only what git tracks: local-only material (flash_local/ overlay, the
    # generated wifi.toml, personal files) is structurally excluded from the
    # distributed bundle. The runtime settings come from the wasm config,
    # never from whatever the last target build staged into flash/etc.
    files = `git -C #{ROOT_DIR} ls-files -z flash`.split("\0")
    abort "wasm:webflash: git ls-files returned nothing" if files.empty?
    # Rights: the tunes under usr/share/sounds/nsf are ours to publish and
    # ship, so the player has something to play on the open web. Anything
    # else with that extension does not -- a tune tracked elsewhere would be
    # somebody's music riding along, which is a different act from having a
    # file on a board in one's hand. wasm:scan asserts the same rule.
    files = files.reject { |f| f.end_with?(".nsf") && !f.start_with?("flash/usr/share/sounds/nsf/") }
    # /app/usr is mounted from the browser's own storage, the way /home is, so
    # the bundle must put nothing there -- the placeholder that keeps the
    # directory in git would otherwise be unpacked over the mount.
    files = files.reject { |f| f.start_with?("flash/app/usr/") }
    # What no board's image carries (config/storage_exclude_common.txt: the
    # test apps, the test tones) stays in the development
    # bundle, which the regression tools drive, and is left out of a
    # published one (wasm:site, wasm:deploy set FMRB_RELEASE=1 before the
    # bundle is made).
    if ENV["FMRB_RELEASE"] == "1"
      common = File.readlines(File.join(ROOT_DIR, "config/storage_exclude_common.txt"))
                   .map { |l| l.sub(/#.*/, "").strip }.reject(&:empty?)
      # The GPIO viewer reads a board's pins and the serial terminal its UART;
      # the browser has neither (doc/archive/launcher_curation: in the boards' images
      # only).
      common += %w[app/tool/gpio_viewer.app.rb app/tool/gpio_viewer.app.toml
                   app/tool/serial_terminal.app.rb app/tool/serial_terminal.app.toml]
      # The old RPG demo is in no published bundle: the App Store has its
      # successor (family-mruby-apps rpg_demo).
      common << "app/game/rpg_demo"
      files = files.reject do |f|
        rel = f.sub(%r{\Aflash/}, "")
        common.any? { |e| rel == e || rel.start_with?("#{e}/") }
      end
    end
    files.each do |f|
      dest = File.join(staging, f.sub(%r{\Aflash/}, ""))
      mkdir_p File.dirname(dest)
      cp File.join(ROOT_DIR, f), dest
    end
    # The ROS 2 message types of Asterism (doc/ruby_asterism, B1). Generated
    # by the root `rake setup` from the pinned asterism checkout (its
    # data/msgs, licences included), so not tracked here -- the device image
    # gets them from the working tree, and the bundle has to be told.
    msgs = File.join(ROOT_DIR, ASTERISM_MSGS_DIR)
    Rake::Task["setup"].invoke unless Dir.exist?(msgs)
    abort "wasm:webflash: #{ASTERISM_MSGS_DIR} is missing (rake setup makes it)" unless Dir.exist?(msgs)
    mkdir_p File.join(staging, "usr/share/asterism")
    cp_r msgs, File.join(staging, "usr/share/asterism/msgs")
    # Asterism::Transfer, which the transfer app loads: the same source.
    xfer = File.join(ROOT_DIR, ASTERISM_TRANSFER_DIR)
    abort "wasm:webflash: #{ASTERISM_TRANSFER_DIR} is missing (rake setup makes it)" unless Dir.exist?(xfer)
    cp_r xfer, File.join(staging, "usr/share/asterism/transfer")
    # The node profile's icon (V2.5): the browser build shows its own, at the
    # place every build reads (/usr/share/asterism/icon.png), as the
    # wallpaper below does with /data.
    cp File.join(ROOT_DIR, "flash/usr/share/asterism/icon_browser.png"),
       File.join(staging, "usr/share/asterism/icon.png")
    # The desktop on non-esp32 platforms (wasm included) loads the wallpaper
    # from /data -- on the sim a kernel file-sync puts it there. The web
    # default theme is cyberpunk, so the DEFAULT /data wallpaper is the neon
    # one: the page's JS only has work to do when the user picks classic
    # (a stale cached main.js then cannot leave the default half-applied).
    mkdir_p File.join(staging, "data")
    cp File.join(ROOT_DIR, "flash/usr/share/backgrounds/bg_cyber_426x240.png"),
       File.join(staging, "data/bg_426x240.png")
    mkdir_p File.join(staging, "etc")
    cp File.join(ROOT_DIR, "config/boards/wasm/system_conf.toml"),
       File.join(staging, "etc/system_conf.toml")
    cp File.join(ROOT_DIR, "config/boards/wasm/system_conf.toml"),
       File.join(staging, "etc/system_conf.factory.toml")
    # System service list. flash/etc/services.toml is generated, so it is not
    # tracked and never staged (the tts key is in flash/etc/secrets.toml, which
    # is not tracked either and has no place in a browser bundle at all) --
    # the browser gets its own list from config/, holding only the services
    # that can work without a network.
    cp File.join(ROOT_DIR, "config/services_wasm.toml"),
       File.join(staging, "etc/services.toml")
    # Which app opens which file (the file manager's double click, the shell's
    # open). Generated into flash/etc on the other builds, so not tracked; the
    # browser gets the same table.
    cp File.join(ROOT_DIR, "config/associations.toml"),
       File.join(staging, "etc/associations.toml")
    # The editor's F1 help. Generated from the long half of sig/'s doc
    # comments, so it is not tracked either -- and staging only tracked files
    # meant the browser had never had any of it, while a device did (its
    # storage image is built from the working tree). Made here so a bundle
    # cannot be built from a stale one.
    Rake::Task["ti:help"].invoke
    help_src = File.join(ROOT_DIR, "flash/help")
    if Dir.exist?(help_src)
      Dir.glob(File.join(help_src, "**/*")).select { |f| File.file?(f) }.each do |f|
        dest = File.join(staging, "help", f.sub(help_src + "/", ""))
        mkdir_p File.dirname(dest)
        cp f, dest
      end
    end
    # Belt and braces: refuse to ship anything that smells like a credential.
    bad = files.grep(%r{wifi\.toml|secrets})
    abort "wasm:webflash: refusing to stage #{bad.inspect}" unless bad.empty?
    puts "webflash: #{files.length} tracked files + wasm system_conf"
  end

  desc "Build the browser bundle (core_web.js/.wasm/.data + wasm/web page)"
  task :web => [:webflash, :mrb, "webcrt:gen"] do
    # The Spinel programs, into gen/hosted (shared with the native program;
    # nothing when they are up to date).
    spinel_gen!("hosted")
    # The sources the bundle is made from, for the stale-build guard of rake
    # wasm:serve and web_up (tools/build_stamp.rb).
    stamp_state = FmrbBuildStamp.state(ROOT_DIR, :web)
    emcmake = wasm_emcmake!
    sh "#{emcmake} cmake -S #{WASM_DIR} -B #{WASM_BUILD_DIR} #{wasm_cmake_args}"
    # The packed .data is produced at link time; the staging just changed, so
    # force the link step to run again.
    rm_f Dir[File.join(WASM_BUILD_DIR, "core_web.{js,wasm,data}")]
    sh "cmake --build #{WASM_BUILD_DIR} -j#{ENV['JOBS'] || 4} --target core_web"
    FmrbBuildStamp.write(ROOT_DIR, :web, WASM_BUILD_DIR, state: stamp_state)
  end

  # ---- distribution -------------------------------------------------------
  #
  # What the browser bundle may contain is decided in wasm:webflash (git-tracked
  # flash/ only). wasm:scan is the check on the RESULT: it reads back what the
  # linker actually packed, so a mistake anywhere between the staging and the
  # .data still gets caught before the directory is handed to anyone.

  # Literal strings that must never appear in the packed filesystem, gathered
  # from this machine rather than guessed: the developer's own key and WiFi
  # credentials are exactly what an accidental staging would leak.
  def wasm_local_secrets
    out = []
    key_file = File.expand_path("~/.openai_key")
    out << File.read(key_file).strip if File.exist?(key_file)
    # Only the keys that actually name a credential. Taking every `k = "v"`
    # pair instead matched the service names ("tts.rb", "pool.ntp.org") that
    # legitimately appear in the shipped files, which is a check that cries
    # wolf and then gets ignored.
    cred = /^\s*(?:password|passwd|psk|ssid|api_key|apikey|key|token|secret)\s*=\s*"([^"]+)"/i
    ["flash/etc/wifi.toml", "config/wifi.toml", "config/wifi_p4.toml",
     "flash/etc/services.toml", "flash/etc/secrets.toml",
     "flash/home/secrets.toml"].each do |rel|
      path = File.join(ROOT_DIR, rel)
      next unless File.exist?(path)
      File.read(path).scan(cred) { |(v)| out << v }
    end
    out.reject { |v| v.nil? || v.strip.length < 6 }.uniq
  end

  desc "Check the packed browser bundle: no credentials, no untracked files"
  task :scan do
    js   = File.join(WASM_BUILD_DIR, "core_web.js")
    data = File.join(WASM_BUILD_DIR, "core_web.data")
    abort "#{data} not found; run rake wasm:web first" unless File.exist?(data)

    problems = []

    # 1. What the linker packed, read back out of the loader metadata, against
    #    what the staging holds. Anything in one and not the other is a bug in
    #    the packing, not a matter of opinion.
    packed = File.read(js).scan(/filename:"(\/flash\/[^"]*)"/).flatten.sort
    staging = File.join(WASM_BUILD_DIR, "webflash")
    staged = Dir.glob(File.join(staging, "**/*"), File::FNM_DOTMATCH)
                .select { |f| File.file?(f) }
                .map { |f| "/flash" + f.sub(staging, "") }.sort
    (packed - staged).each { |f| problems << "packed but not staged: #{f}" }
    (staged - packed).each { |f| problems << "staged but not packed: #{f}" }

    # 2. Untracked material. The staging copies git ls-files output, so this
    #    can only fire if something else wrote into build/webflash.
    tracked = `git -C #{ROOT_DIR} ls-files -z flash`.split("\0")
                .map { |f| "/" + f }.to_set
    generated = ["/flash/etc/system_conf.toml", "/flash/etc/system_conf.factory.toml",
                 "/flash/etc/services.toml", "/flash/etc/associations.toml",
                 "/flash/data/bg_426x240.png"].to_set
    packed.each do |f|
      next if tracked.include?(f) || generated.include?(f)
      # The editor's help tree, made by ti:help from sig/ at staging time.
      next if f.start_with?("/flash/help/")
      # Asterism's message types, copied from the pinned asterism checkout.
      next if f.start_with?("/flash/usr/share/asterism/msgs/")
      next if f.start_with?("/flash/usr/share/asterism/transfer/")
      problems << "packed file is neither tracked nor a known generated one: #{f}"
    end
    # The secrets file by name, whatever else let it in: it holds keys and the
    # browser has nothing to do with one.
    packed.select { |f| File.basename(f).start_with?("secrets.toml") }.each do |f|
      problems << "secrets file packed into the public bundle: #{f}"
    end

    # 3. The blob itself, against this machine's real secrets. Byte search, so
    #    it does not matter which file a value would have arrived in.
    blob = File.binread(data)
    wasm_local_secrets.each do |secret|
      problems << "a local credential appears in core_web.data" if blob.include?(secret)
    end
    # And the shapes a key takes even when this machine has none to compare.
    packed.select { |f| f.end_with?(".nsf") && !f.start_with?("/flash/usr/share/sounds/nsf/") }.each do |f|
      problems << "NSF tune from outside usr/share/sounds/nsf in the public bundle (rights): #{f}"
    end
    { "OpenAI-style key" => /sk-[A-Za-z0-9_-]{20}/,
      "PEM private key"  => /BEGIN [A-Z ]*PRIVATE KEY/ }.each do |what, re|
      problems << "#{what} found in core_web.data" if blob =~ re
    end

    unless problems.empty?
      abort "wasm:scan found #{problems.length} problem(s):\n  " + problems.join("\n  ")
    end
    puts "wasm:scan: #{packed.length} packed files, no credentials, no unexpected content"
  end

  # A short content hash over everything the page loads. Every URL carries it,
  # so a browser can never pair a fresh .data with a cached main.js -- the
  # half-old page that bit us once during development.
  def wasm_dist_version(files)
    require "digest"
    d = Digest::SHA256.new
    files.each { |f| d.update(File.binread(f)) }
    d.hexdigest[0, 12]
  end

  # The OS version the page says it is (?receive= answers it): FMRB_OS_VERSION
  # of fmrb.h, the one the firmware itself reports.
  def wasm_os_version
    h = File.read(File.join(ROOT_DIR, "components/fmrb_common/include/fmrb.h"))
    h[/^#define FMRB_OS_VERSION "([^"]+)"/, 1] or abort "wasm:dist: no FMRB_OS_VERSION in fmrb.h"
  end

  # The template of the page's "App as HTML" (doc/html_export), or nil and why
  # there is none: edge/build/family_mruby.png, made at this very commit, so that
  # an app runs in the file on the machine it was written on.
  def wasm_app_template
    return nil, "NO_APP_TEMPLATE=1" if ENV["NO_APP_TEMPLATE"] == "1"
    file = File.join(EDGE_BUILD_DIR, "family_mruby.png")
    return nil, "there is no #{file}" unless File.exist?(file)
    made = File.binread(file)[/fmruby-core at (\h{40})/n, 1]
    head = `git -C #{ROOT_DIR} rev-parse HEAD`.strip
    return nil, "#{file} was made at #{made.to_s[0, 8]}, and this is #{head[0, 8]}" unless made == head
    file
  end

  # A published page has it. Asked before the build, which takes minutes.
  task :app_template do
    next if ENV["NO_APP_TEMPLATE"] == "1"
    template, why = wasm_app_template
    abort "The page's \"App as HTML\" needs the machine as one file: #{why}.\n" \
          "Make it with rake edge:mruby && rake edge:png, or set NO_APP_TEMPLATE=1 to publish without it." unless template
  end

  desc "Assemble a self-contained, publishable directory in wasm/build/dist"
  task :dist => [:web, :scan] do
    dist = File.join(WASM_BUILD_DIR, "dist")
    web  = File.join(WASM_DIR, "web")
    rm_rf dist
    mkdir_p dist

    payload = %w[core_web.js core_web.wasm core_web.data].map { |f| File.join(WASM_BUILD_DIR, f) }
    page    = [File.join(web, "main.js"), File.join(web, "crt.js"), File.join(web, "audio-worklet.js"),
               File.join(ROOT_DIR, "tools/web/remote/keymap.js"),
               File.join(web, "vendor/coi-serviceworker.js"),
               # the Web apps (doc/rack_server N11b): the page's relay, and the
               # Service Worker that runs coi-serviceworker inside it
               File.join(web, "webapps.js"), File.join(web, "sw.js"),
               File.join(web, "apphtml.js")]
    # Fetched when "App as HTML" is pressed. The module as .js: there are
    # servers that do not know .mjs, and a browser takes a module only as
    # JavaScript.
    template, no_template = wasm_app_template
    on_demand = { File.join(EDGE_DIR, "html/export.mjs") => "app_html_export.js" }
    on_demand[template] = File.basename(template) if template
    version = wasm_dist_version(payload + page + on_demand.keys)

    (payload + page).each { |f| cp f, File.join(dist, File.basename(f)) }
    on_demand.each { |f, name| cp f, File.join(dist, name) }

    # The page is written for development (module and keymap out of the build
    # and tool trees); here everything sits beside index.html, and every URL
    # gets the version. Anchors are asserted rather than best-effort: a silent
    # miss would publish a page that loads nothing.
    html = File.read(File.join(web, "index.html"))
    {
      %q{src="vendor/coi-serviceworker.js"}     => %Q{src="coi-serviceworker.js?v=#{version}"},
      %q{src="webapps.js"}                      => %Q{src="webapps.js?v=#{version}"},
      %q{src="../../tools/web/remote/keymap.js"} => %Q{src="keymap.js?v=#{version}"},
      %q{src="../build/core_web.js"}            => %Q{src="core_web.js?v=#{version}"},
      %q{src="crt.js"}                          => %Q{src="crt.js?v=#{version}"},
      %q{src="main.js"}                         => %Q{src="main.js?v=#{version}"},
      %q{src="apphtml.js"}                      => %Q{src="apphtml.js?v=#{version}"},
      %q{code: '../../edge/html/export.mjs'}    => %Q{code: 'app_html_export.js?v=#{version}'},
      %q{template: '../../edge/build/family_mruby.png'} =>
        %Q{template: '#{"family_mruby.png?v=#{version}" if template}'},
      %q{window.FMRB_WASM_BASE = '../build/';}  => %q{window.FMRB_WASM_BASE = '';},
      %q{window.FMRB_WASM_VER = '';}            => %Q{window.FMRB_WASM_VER = '?v=#{version}';},
      %q{window.FMRB_OS_VERSION = '';}          => %Q{window.FMRB_OS_VERSION = '#{wasm_os_version}';},
      %q{window.FMRB_DEV_MARK = '';}            => %Q{window.FMRB_DEV_MARK = '#{wasm_dev_mark}';},
    }.each do |from, to|
      abort "wasm:dist: anchor not found in index.html: #{from}" unless html.include?(from)
      html = html.sub(from, to)
    end
    File.write(File.join(dist, "index.html"), html)

    total = Dir.glob(File.join(dist, "*")).sum { |f| File.size(f) }
    mark = wasm_dev_mark
    puts "wasm:dist: #{dist} (version #{version}, #{(total / 1024.0 / 1024).round(2)} MB" +
         (mark.empty? ? ")" : ", trial build: dev #{mark})")
    puts "  without the template of \"App as HTML\": #{no_template} (rake edge:png makes it)" unless template
    puts "  serve it with any static server, e.g.:"
    puts "    (cd #{dist} && python3 -m http.server 8007)"
    puts "  coi-serviceworker supplies the cross-origin isolation, so no headers are needed."
  end

  # docs/studio, because the site already says so: getting_started/studio.md
  # and its Japanese twin were written and committed ahead of the page they
  # point at, and they link to /studio/.
  #
  # The org site (family-mruby.github.io) is MkDocs, deployed with
  # `mkdocs gh-deploy`, so ONLY what sits under its docs/ reaches the web --
  # a directory at that repo's root would never be published. MkDocs copies
  # anything that is not Markdown through untouched, which is exactly what a
  # self-contained page wants: no theme, no nav, no rewriting.
  #
  # GitHub Pages cannot send COOP/COEP, and does not need to: coi-serviceworker
  # supplies the isolation from inside the page (at the cost of one reload on a
  # first visit). That is the same reason wasm:dist says any static server will
  # do.
  #
  # The .gz copies wasm:deploy makes are deliberately not carried over. They
  # exist for nginx's gzip_static; Pages compresses on its own, and shipping
  # them would double what the site repository carries forever.
  # A published bundle goes without the test apps (wasm:webflash). Set before
  # :dist makes the bundle; wasm/build/dist is then the release one until the
  # next plain wasm:dist (the regression tools want that one).
  task :release_bundle do
    ENV["FMRB_RELEASE"] = "1"
  end

  # The published studio never carries the trial mark (FMRB_WEB_DEV), even
  # when the shell that publishes it still has it set.
  task :no_dev_mark do
    ENV.delete("FMRB_WEB_DEV")
  end

  desc "Stage the bundle into the docs site for GitHub Pages (FMRB_SITE_DIR=path to family-mruby.github.io)"
  task :site => [:app_template, :no_dev_mark, :release_bundle, :dist] do
    # Where the site is checked out. tmp/ first: that is the working clone
    # inside this tree, and it is the one being published from; the sibling of
    # family-mruby is the other place it turns up. FMRB_SITE_DIR beats both.
    site = ENV["FMRB_SITE_DIR"] || [
      File.expand_path("../tmp/family-mruby.github.io", ROOT_DIR),
      File.expand_path("../../family-mruby.github.io", ROOT_DIR),
    ].find { |d| File.exist?(File.join(d, "mkdocs.yml")) }
    abort "no checkout of the site found (set FMRB_SITE_DIR)" if site.nil?
    abort "not a checkout of the site: #{site} (set FMRB_SITE_DIR)" unless
      File.exist?(File.join(site, "mkdocs.yml"))
    dist = File.join(WASM_BUILD_DIR, "dist")
    dest = File.join(site, "docs", "studio")
    rm_rf dest
    mkdir_p dest
    files = Dir.glob(File.join(dist, "*")).reject { |f| f.end_with?(".gz") }
    files.each { |f| cp f, File.join(dest, File.basename(f)) }
    total = files.sum { |f| File.size(f) }
    puts "wasm:site: #{files.length} files, #{(total / 1024.0 / 1024).round(2)} MB -> #{dest}"
    puts "  commit them in that repository; its deploy workflow publishes"
    puts "  https://family-mruby.github.io/studio/"
  end

  desc "Copy the built bundle to a host that serves it (FMRB_WEB_DEST=user@host:/path)"
  task :deploy => [:app_template, :no_dev_mark, :release_bundle, :dist] do
    dest = ENV["FMRB_WEB_DEST"] or
      abort "set FMRB_WEB_DEST, e.g. FMRB_WEB_DEST=host:/var/www/fmrb-web/ rake wasm:deploy"
    dist = File.join(WASM_BUILD_DIR, "dist")
    # Pre-compressed copies for nginx's gzip_static (5.2MB of wasm goes out as
    # 2.2MB, and nothing is compressed per request). A server without
    # gzip_static ignores them.
    %w[core_web.wasm core_web.data core_web.js main.js].each do |f|
      sh "gzip -9 -k -f #{File.join(dist, f)}"
    end
    sh "rsync -a --delete #{dist}/ #{dest}"
    puts "wasm:deploy: #{dist} -> #{dest}"
    puts "  the host must send COOP/COEP itself, or the page falls back to"
    puts "  coi-serviceworker and a reload on the first visit"
  end

  desc "Serve the repo with COOP/COEP for the wasm page (PORT=n, default 8006; DIST=1 serves build/dist with probe-hold, for headless checks of the real artifacts)"
  task :serve do
    # The development page loads wasm/build/core_web.*: refuse to serve a
    # bundle older than the sources (STALE_OK=1 serves it anyway). DIST=1
    # serves a made distribution (wasm:dist, maybe a release one), which is
    # not checked. No bundle at all: nothing to be stale.
    if !ENV["DIST"] && File.exist?(File.join(WASM_BUILD_DIR, "core_web.js")) &&
       (why = FmrbBuildStamp.refusal(ROOT_DIR, :web, WASM_BUILD_DIR))
      abort "wasm:serve: #{why}"
    end
    port = (ENV["PORT"] || 8006).to_i
    root = ENV["DIST"] ? File.join(WASM_BUILD_DIR, "dist") : ROOT_DIR
    puts "open http://localhost:#{port}/" + (ENV["DIST"] ? "" : "wasm/web/index.html")
    require "webrick"
    require "json"
    server = WEBrick::HTTPServer.new(Port: port, DocumentRoot: root)
    # The page-driving relay (tools/fmrb_web.rb -> here -> the page's ?drive=1
    # loop -> back). The browser cannot be reached from a shell, but it can
    # come and ask, so the queue lives here: the tool posts a command and
    # waits, the page collects it and posts the answer, the tool is released.
    drive = { m: Mutex.new, cv: ConditionVariable.new, seq: 0,
              pending: [], results: {} }
    # SharedArrayBuffer needs cross-origin isolation; GitHub Pages gets the
    # same effect from coi-serviceworker in P5.
    server.mount_proc("") do |req, res|
      # Probe aid: an "image" that answers after ?ms=N. A page that references
      # it before the load event keeps headless Chrome's --screenshot waiting
      # until the firmware has actually booted (main.js ?autostart&holdload=).
      # The tool's end: enqueue, then wait here for the page to answer.
      if req.path.end_with?("/drive/cmd") && req.request_method == "POST"
        cmd = JSON.parse(req.body)
        id = nil
        drive[:m].synchronize do
          drive[:seq] += 1
          id = drive[:seq]
          drive[:pending] << cmd.merge("id" => id)
          drive[:cv].broadcast
          deadline = Time.now + ((cmd["timeout"] || 20).to_f)
          until drive[:results].key?(id) || Time.now > deadline
            drive[:cv].wait(drive[:m], 0.2)
          end
        end
        answer = drive[:m].synchronize { drive[:results].delete(id) }
        res.status = answer ? 200 : 504
        res["Content-Type"] = "application/json"
        res.body = answer || JSON.dump("error" => "the page did not answer")
        next
      end
      # The page's end: take the next command (204 when there is none), and
      # post results back.
      if req.path.end_with?("/drive/cmd")
        cmd = nil
        drive[:m].synchronize do
          drive[:cv].wait(drive[:m], 1.0) if drive[:pending].empty?
          cmd = drive[:pending].shift
        end
        if cmd
          res.status = 200
          res["Content-Type"] = "application/json"
          res.body = JSON.dump(cmd)
        else
          res.status = 204
          res.body = ""
        end
        next
      end
      if req.path.end_with?("/drive/res")
        body = JSON.parse(req.body)
        drive[:m].synchronize do
          drive[:results][body["id"]] = JSON.dump(body)
          drive[:cv].broadcast
        end
        res.status = 200
        res.body = "ok"
        next
      end
      if req.path.end_with?("/probe-hold")
        sleep((req.query["ms"] || "0").to_i / 1000.0)
        res.status = 200
        res["Content-Type"] = "image/gif"
        res.body = ["47494638396101000100800000000000ffffff21f90401000000002c00000000010001000002024401003b"].pack("H*")
        next
      end
      WEBrick::HTTPServlet::FileHandler.new(server, root).service(req, res)
      res["Cross-Origin-Opener-Policy"] = "same-origin"
      res["Cross-Origin-Embedder-Policy"] = "require-corp"
      # Development server: a cached main.js next to a fresh .data made the
      # page half-old once already. Published pages (P5) version their URLs
      # instead.
      res["Cache-Control"] = "no-cache"
    end
    trap("INT") { server.shutdown }
    server.start
  end

  desc "Run the wasm core under node (SECONDS=n to bound the run, default 30)"
  task :run do
    node = wasm_node!
    secs = (ENV["SECONDS"] || 30).to_i
    js = File.join(WASM_BUILD_DIR, "core.js")
    abort "#{js} not found; run rake wasm:core first" unless File.exist?(js)
    # NODERAWFS resolves the flash/ directory relative to the process cwd, so
    # run from the repo root, exactly where the Linux sim runs.
    sh "cd #{ROOT_DIR} && timeout #{secs} #{node} #{js} ; true"
  end

  desc "Build and run the FreeRTOS wasm port proof of concept under node (REPS=n to repeat)"
  task :poc => :build do
    node = wasm_node!
    poc = File.join(WASM_BUILD_DIR, "poc.js")
    reps = (ENV["REPS"] || 1).to_i
    failures = []

    reps.times do |i|
      puts "--- wasm:poc run #{i + 1}/#{reps} ---" if reps > 1
      output = IO.popen([node, poc], err: [:child, :out], &:read)
      ok = $?.success?
      puts output

      # The exit status is the verdict, but read the summary line back too: a
      # run that dies partway through still exits non-zero, and this says how
      # far it got.
      summary = output[/^POC RESULT: (\d+)\/(\d+)$/, 0]
      if summary.nil?
        failures << "run #{i + 1}: no POC RESULT line (the run did not finish)"
      elsif !ok || $1 != $2
        failures << "run #{i + 1}: #{summary}"
      end
    end

    unless failures.empty?
      abort "wasm:poc failed:\n  " + failures.join("\n  ")
    end
    puts "wasm:poc: all checks passed in #{reps} run(s)"
  end

  desc "Remove the wasm build directory"
  task :clean do
    rm_rf WASM_BUILD_DIR
  end
end
