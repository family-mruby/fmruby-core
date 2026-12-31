# rakelib/edge.rake
# The edge target: Family mruby as WebAssembly without threads, the tasks as
# Emscripten fibers (hosted/port/port_fiber.c), for hosts that allow neither
# wasm threads nor a call that sleeps. Plan: doc/cloudflare/plan.md.
#
# Same toolchain as the browser build (rakelib/wasm.rake), its own CMake
# (edge/), its own build directory and its own libmruby: the browser build's
# objects are compiled with -pthread and cannot be linked here.

EDGE_DIR = File.expand_path("edge", ROOT_DIR)
EDGE_MRUBY_BUILD = "family-mruby-edge"
EDGE_BUILD_DIR = ENV["FMRB_EDGE_BUILD_DIR"].to_s.empty? ? File.join(EDGE_DIR, "build")
                                                         : File.expand_path(ENV["FMRB_EDGE_BUILD_DIR"], ROOT_DIR)

def edge_configure!
  sh "#{wasm_emcmake!} cmake -S #{EDGE_DIR} -B #{EDGE_BUILD_DIR} " \
     "-DCMAKE_BUILD_TYPE=Release #{ENV['EDGE_CMAKE_ARGS']}".strip
end

def edge_build!(*targets)
  sh "cmake --build #{EDGE_BUILD_DIR} -j#{ENV['JOBS'] || 4} --target #{targets.join(' ')}"
end

namespace :edge do
  desc "Build and run the fiber port's tests under node (REPS=n to repeat)"
  task :poc => "hosted:m5gfx" do
    edge_configure!
    edge_build! "poc", "poc_stop_clock", "fiber_poc"
    node = wasm_node!
    runner = File.join(EDGE_DIR, "tools/run_poc.js")
    runs = [["poc.js"], ["poc_stop_clock.js", "--stop-clock"],
            ["fiber_poc.js"], ["fiber_poc.js", "--stop-clock"]]
    failures = []
    (ENV["REPS"] || 1).to_i.times do |i|
      runs.each do |file, *args|
        name = "run #{i + 1} #{[file, *args].join(' ')}"
        output = IO.popen([node, runner, File.join(EDGE_BUILD_DIR, file), *args],
                          err: [:child, :out], &:read)
        ok = $?.success?
        # Everything the first time and when it fails, later the summary.
        summary = output[/^POC RESULT: (\d+)\/(\d+)$/, 0]
        good = ok && summary && $1 == $2
        puts "--- #{name} ---", (i.zero? || !good ? output : summary)
        failures << "#{name}: #{summary || 'no POC RESULT line (the run did not finish)'}" unless good
      end
    end
    abort "edge:poc failed:\n  " + failures.join("\n  ") unless failures.empty?
    puts "edge:poc: all checks passed"
  end

  # As rake wasm:mruby: the root setup refreshes the gem copies first.
  desc "Cross-build libmruby for the edge target (run before edge:core)"
  task :mruby => ["^setup", "hosted:m5gfx"] do
    wasm_emcmake!
    picoruby = File.expand_path("components/picoruby-esp32/picoruby", ROOT_DIR)
    config = File.expand_path("lib/upstream/family_mruby_edge.rb", ROOT_DIR)
    sh "cd #{picoruby} && MRUBY_CONFIG=#{config} rake"
  end

  desc "Regenerate stale mruby app/kernel bytecode"
  task :mrb do
    hosted_regen_mrb!("edge:mrb", EDGE_MRUBY_BUILD, "edge:mruby")
  end

  # The storage of a first boot: the flash tree the browser bundle packs
  # (tracked files and the browser's settings), as real files for comparing
  # with the threaded build and as the pack the edge host brings.
  desc "Stage edge/build/root/flash and pack it into edge/build/flash.pack"
  task :flash => "wasm:webflash" do
    root = File.join(EDGE_BUILD_DIR, "root")
    rm_rf root
    mkdir_p root
    cp_r File.join(WASM_BUILD_DIR, "webflash"), File.join(root, "flash")
    mkdir_p %w[home app/usr].map { |d| File.join(root, "flash", d) }
    # The apps that only this target has (edge/apps/<category>/), as the others
    # tracked files only, with an icon on the desktop.
    icons = File.join(root, "flash/usr/share/desktop/desktop.toml")
    added = `git -C #{ROOT_DIR} ls-files -z edge/apps`.split("\0").map do |f|
      to = f.sub(%r{\Aedge/apps/}, "app/")
      mkdir_p File.dirname(File.join(root, "flash", to))
      cp File.join(ROOT_DIR, f), File.join(root, "flash", to)
      %Q{  "/#{to}",\n} if to.end_with?(".app.rb")
    end
    text = File.read(icons)
    at = text.index(/^  "linux:/) or abort "edge:flash: no place for an icon in #{icons}"
    File.write(icons, text.insert(at, added.compact.reverse.join))
    ruby File.join(EDGE_DIR, "tools/pack.rb"), File.join(root, "flash"), File.join(EDGE_BUILD_DIR, "flash.pack")
  end

  desc "Build the firmware for the edge target (needs edge:mruby once)"
  task :core => ["^setup", "hosted:m5gfx", :mrb] do
    spinel_gen!("hosted")
    edge_configure!
    edge_build! "core"
  end

  # wasm/tools/drive.js on this build; its commands are in its header.
  # CMDS="wait:4000 launch:default/shell shot:/tmp/a.png" ARGS=--stop-clock
  desc "Run the edge firmware under node and take its picture (CMDS=, ARGS=)"
  task :run => :flash do
    out = File.join(EDGE_BUILD_DIR, "first_frame.png")
    cmds = ENV["CMDS"] || "wait:4000 mem: shot:#{out}"
    sh "cd #{File.join(EDGE_BUILD_DIR, 'root')} && " \
       "#{wasm_node!} #{File.join(WASM_DIR, 'tools/drive.js')} --edge " \
       "--core=#{File.join(EDGE_BUILD_DIR, 'core.js')} #{ENV['ARGS']} #{cmds}"
  end

  desc "Save the edge machine and resume it in other processes (REPS=n, KEEP=dir)"
  task :resume => :flash do
    wasm_node!
    keep = ENV["KEEP"].to_s.empty? ? "" : "--keep=#{ENV['KEEP']} "
    ruby "#{File.join(EDGE_DIR, 'tools/resume_test.rb')} --reps=#{ENV['REPS'] || 1} #{keep}" \
         "#{File.join(EDGE_BUILD_DIR, 'core.js')}"
  end

  # ---- the Cloudflare Worker (edge/worker/), on this PC only ----
  #
  # None of this uses a Cloudflare account: wrangler dev runs the Worker in a
  # local workerd that listens on 127.0.0.1.
  namespace :worker do
    worker = File.join(EDGE_DIR, "worker")

    file File.join(worker, "node_modules/.package-lock.json") => File.join(worker, "package-lock.json") do
      sh "cd #{worker} && npm ci --no-audit --no-fund"
    end

    desc "Build the firmware for the Worker and stage its page (needs edge:mruby once)"
    task :build => ["^setup", "hosted:m5gfx", :mrb, "edge:flash",
                    File.join(worker, "node_modules/.package-lock.json")] do
      spinel_gen!("hosted")
      edge_configure!
      edge_build! "core_worker"
      site = File.join(EDGE_BUILD_DIR, "site")
      rm_rf site
      mkdir_p site
      cp Dir[File.join(worker, "page/*")] +
         [File.join(worker, "src/frames.mjs"), File.join(worker, "src/sound.mjs"), File.join(ROOT_DIR, "tools/web/remote/keymap.js"),
          File.join(EDGE_BUILD_DIR, "flash.pack")], site
    end

    desc "Run the Worker on 127.0.0.1 (PORT=8790)"
    task :dev => :build do
      sh "node #{File.join(worker, 'tools/dev.mjs')} --port=#{ENV['PORT'] || 8790}"
    end

    # A copy of the site as edge/build/<name>, with the programs of
    # edge/worker/tools/<apps> on the desktop in place of most others: it has
    # room for ten (the places are in tools/wake.mjs).
    test_site = lambda do |name, apps, before, after|
      site = File.join(EDGE_BUILD_DIR, name)
      root = File.join(EDGE_BUILD_DIR, name.sub("site", "root"))
      rm_rf [site, root]
      cp_r File.join(EDGE_BUILD_DIR, "site"), site
      cp_r File.join(EDGE_BUILD_DIR, "root"), root
      place = File.join(root, "flash/app/edge_test")
      mkdir_p place
      cp Dir[File.join(worker, "tools", apps, "*")], place
      icons = File.join(root, "flash/usr/share/desktop/desktop.toml")
      names = before + Dir[File.join(place, "*.app.rb")].sort.map { |f| "/app/edge_test/#{File.basename(f)}" } + after
      File.write(icons, File.read(icons).sub(/^apps = \[.*?^\]/m, "apps = #{names.inspect}"))
      ruby File.join(EDGE_DIR, "tools/pack.rb"), File.join(root, "flash"), File.join(site, "flash.pack")
    end

    task :test_site => :build do
      duel = "/app/game/trail_duel/trail_duel.app.rb"
      test_site.call("site_test", "apps", %w[desktop/launcher default/editor /app/game/breakout/breakout.app.py
                                             /app/demo/long_diary/long_diary.app.rb], [duel])
      test_site.call("site_sound", "sound_apps", %w[desktop/launcher default/editor], [duel])
    end

    desc "Test the Worker in a local workerd (REPS=n, ONLY=test, wake or sound)"
    task :test => :test_site do
      ruby File.join(EDGE_DIR, "tools/trail_rules_test.rb")
      %w[test wake sound].each do |name|
        next unless [nil, "", name].include?(ENV["ONLY"])
        sh "node --no-warnings #{File.join(worker, "tools/#{name}.mjs")} --reps=#{ENV['REPS'] || 1}"
      end
    end

    desc "Measure what the sound costs in a local workerd (six minutes)"
    task :measure_sound => :test_site do
      sh "node --no-warnings #{File.join(worker, 'tools/sound_measure.mjs')}"
    end

    # The native program as the machine at home, with the sleep of the edge
    # target. rake native:mruby without the variable takes it out again.
    task :native_home do
      sh({ "FMRB_NATIVE_LONG_SLEEP" => "1" }, "rake native:mruby native:core")
    end

    desc "Test apps that go from the native program to the Worker and back (REPS=n)"
    task :test_away => [:build, :native_home] do
      sh "node --no-warnings #{File.join(worker, 'tools/away.mjs')} --reps=#{ENV['REPS'] || 1}"
    end

    desc "Measure apps that go from the native program to the Worker and back"
    task :measure_away => [:build, :native_home] do
      sh "node --no-warnings #{File.join(worker, 'tools/away_measure.mjs')}"
    end

    desc "Measure the Worker in a local workerd (CPU time, memory, bytes; four minutes)"
    task :measure => [:build, "edge:core"] do
      sh "node --expose-gc #{File.join(worker, 'tools/memory.mjs')}"
      sh "node #{File.join(worker, 'tools/measure.mjs')}"
    end

    desc "Measure programs that wake with nobody watching (ARGS=--minutes for one sleep of ten minutes)"
    task :measure_wake => :build do
      sh "node --no-warnings #{File.join(worker, 'tools/wake_measure.mjs')} #{ENV['ARGS']}"
    end
  end

  # The commit it names has to be a public one: GPL-3.0 asks for its source.
  desc "Make edge/build/family_mruby.png, which is a machine when it is named .html"
  task :png => "edge:worker:build" do
    commit = `git -C #{ROOT_DIR} rev-parse HEAD`.strip
    out = File.join(EDGE_BUILD_DIR, "family_mruby.png")
    ruby File.join(EDGE_DIR, "png/build.rb"), File.join(EDGE_DIR, "png/picture.png"), out, commit
    cp out, out.sub(/png\z/, "html")
  end

  # The template is the PNG as it was made last (rake edge:png), or another one
  # (TEMPLATE=). No build of the firmware. DESKTOP=1: also a full-screen app has
  # the desktop behind it, as an app with a window always has. GEMS=: a folder
  # like the machine's /home/lib/ruby/gems, from which the gems that the app
  # requires go into the file; GEM=: more of them. What is not found is printed.
  desc "Make an HTML file that starts an app (APP=program or folder, OUT=, DESKTOP=1, PLACE=path on the machine, GEMS=folder, GEM=names)"
  task :html do
    app = ENV["APP"].to_s
    abort "edge:html: APP= names the program or the folder of an app" if app.empty?
    template = ENV["TEMPLATE"] || File.join(EDGE_BUILD_DIR, "family_mruby.png")
    abort "edge:html: no #{template} (rake edge:png makes it)" unless File.exist?(template)
    out = ENV["OUT"] || File.join(EDGE_BUILD_DIR, "#{File.basename(app).sub(/\.app\..*/, '')}.html")
    sh(*[wasm_node!, File.join(EDGE_DIR, "html/make.mjs"), template, app, out,
         ("--desktop" if ENV["DESKTOP"] == "1"), ENV["PLACE"],
         ("--gems=#{ENV['GEMS']}" if ENV["GEMS"]), ("--gem=#{ENV['GEM']}" if ENV["GEM"])].compact)
  end

  desc "Test how an app is put into an HTML file (no build, no browser)"
  task :html_test do
    sh wasm_node!, "--test", File.join(EDGE_DIR, "html/export_test.mjs")
  end

  desc "Remove the edge build directory"
  task :clean do
    rm_rf EDGE_BUILD_DIR
  end
end
