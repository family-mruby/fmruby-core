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

  desc "Remove the edge build directory"
  task :clean do
    rm_rf EDGE_BUILD_DIR
  end
end
