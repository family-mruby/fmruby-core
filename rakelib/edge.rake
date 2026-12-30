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

  # The working directory of a run: the flash tree the browser bundle packs
  # (tracked files and the browser's settings), as real files.
  desc "Stage edge/build/root/flash, a fresh storage for the node runs"
  task :flash => "wasm:webflash" do
    root = File.join(EDGE_BUILD_DIR, "root")
    rm_rf root
    mkdir_p root
    cp_r File.join(WASM_BUILD_DIR, "webflash"), File.join(root, "flash")
    mkdir_p %w[home app/usr].map { |d| File.join(root, "flash", d) }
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

  desc "Remove the edge build directory"
  task :clean do
    rm_rf EDGE_BUILD_DIR
  end
end
