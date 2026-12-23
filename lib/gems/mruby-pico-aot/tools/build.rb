# Builds the PC command `paotc`: this gem's compiler and Prism, for the host.
#
#   PAOT_PRISM  a Prism checkout (default: the one of mruby-compiler in this tree)
#   PAOT_BUILD  where to build (default: build/ in this gem)
#   CC          the compiler (default: gcc)
#
# Nothing is written into the Prism checkout: its generated sources go to the
# build directory too.
require "fileutils"
require "open3"
require "rbconfig"

module PaotBuild
  GEM = File.expand_path("..", __dir__)
  PRISM = File.expand_path(ENV["PAOT_PRISM"] ||
    "../../../components/picoruby-esp32/picoruby/mrbgems/mruby-compiler/lib/prism", GEM)
  DIR = File.expand_path(ENV["PAOT_BUILD"] || "build", GEM)
  CC = ENV["CC"] || "gcc"
  TEMPLATES = %w[ext/prism/api_node.c include/prism/ast.h include/prism/internal/diagnostic.h
                 src/diagnostic.c src/node.c src/tokens.c src/serialize.c src/json.c src/prettyprint.c].freeze
  WARN = %w[-std=gnu11 -Wall -Wextra -Werror].freeze

  module_function

  def run(*cmd, chdir: ".")
    out, st = Open3.capture2e(*cmd, chdir: chdir)
    return if st.success?
    warn out
    abort "paot: failed: #{cmd.join(" ")}"
  end

  # Runs [output, inputs, command] jobs whose output is older than an input
  def make(jobs)
    queue = jobs.reject do |out, ins, _|
      File.exist?(out) && ins.all? { |i| File.mtime(i) <= File.mtime(out) }
    end
    Array.new(8) { Thread.new { while (j = queue.shift) do run(*j[2]) end } }.each(&:join)
  end

  def sources = Dir["#{GEM}/compiler/*.c"].sort
  def includes = ["#{GEM}/include", "#{GEM}/compiler", "#{DIR}/prism/include", "#{PRISM}/include"].map { |d| "-I#{d}" }

  def prism
    abort "paot: no Prism at #{PRISM} (set PAOT_PRISM)" unless File.exist?("#{PRISM}/templates/template.rb")
    gen = "#{DIR}/prism"
    stamp = ["#{PRISM}/config.yml", *Dir["#{PRISM}/templates/**/*"].select { |f| File.file?(f) }]
    make(TEMPLATES.map do |t|
      FileUtils.mkdir_p(File.dirname("#{gen}/#{t}"))
      ["#{gen}/#{t}", stamp, [RbConfig.ruby, "-C", PRISM, "templates/template.rb", t, "#{gen}/#{t}"]]
    end)
    heads = Dir["#{gen}/include/**/*.h"] + Dir["#{PRISM}/include/**/*.h"]
    names = Dir["#{PRISM}/src/*.c"].map { |f| File.basename(f) } | TEMPLATES.grep(/\Asrc/).map { |f| File.basename(f) }
    FileUtils.mkdir_p("#{DIR}/obj")
    jobs = names.map do |n|
      # a checkout that ran Prism's own make has old generated files in src/
      c = File.exist?("#{gen}/src/#{n}") ? "#{gen}/src/#{n}" : "#{PRISM}/src/#{n}"
      o = "#{DIR}/obj/prism_#{n}.o"
      [o, [c, *heads], [CC, "-std=gnu11", "-O2", "-w", "-DPRISM_BUILD_MINIMAL",
                        "-I#{gen}/include", "-I#{PRISM}/include", "-c", c, "-o", o]]
    end
    make(jobs)
    jobs.map(&:first)
  end

  # Object files of the compiler itself, and the command. Returns its path.
  def paotc
    FileUtils.mkdir_p(DIR)
    File.open("#{DIR}/.lock", "w") do |lock|
      lock.flock(File::LOCK_EX)
      lib = prism
      heads = Dir["#{GEM}/{include,compiler,tools}/*.h"]
      jobs = [*sources, "#{GEM}/tools/paotc.c"].map do |c|
        o = "#{DIR}/obj/#{File.basename(c)}.o"
        [o, [c, *heads], [CC, *WARN, "-O2", "-g", *includes, "-c", c, "-o", o]]
      end
      make(jobs)
      objs = jobs.map(&:first)
      make([["#{DIR}/paotc", objs + lib, [CC, *objs, *lib, "-lm", "-o", "#{DIR}/paotc"]]])
    end
    "#{DIR}/paotc"
  end
end
