# frozen_string_literal: true

# The build settings files of fmruby-core, read the dotenv way:
#
#   1. the process environment (the command line)       wins over
#   2. .env               this machine's overrides, not tracked by git, over
#   3. config/build.env   the defaults, tracked
#
# KEY=VALUE lines; # starts a comment (also after a value); an empty value
# counts as not set. Used by the Rakefile and the tools that run without rake
# (tools/fmrb_remote_usb.rb, tools/regress). Shell readers (docker/build.sh,
# the CI workflows) do the same in a few lines of their own.
module FmrbBuildEnv
  CORE_DIR = File.expand_path("..", __dir__)
  # Highest priority first.
  FILES = [".env", "config/build.env"].freeze

  module_function

  def paths(core = CORE_DIR)
    FILES.map { |f| File.join(core, f) }.select { |p| File.exist?(p) }
  end

  # { key => value } of one file.
  def parse(path)
    File.readlines(path).each_with_object({}) do |line, h|
      line = line.strip
      next if line.empty? || line.start_with?("#")
      key, value = line.split("=", 2)
      next unless key && value
      key = key.strip
      value = value.split("#", 2).first.strip
      h[key] = value unless value.empty? || h.key?(key)
    end
  end

  # The files merged, without the environment.
  def settings(core = CORE_DIR)
    paths(core).each_with_object({}) do |p, h|
      parse(p).each { |k, v| h[k] = v unless h.key?(k) }
    end
  end

  # Puts the files' values into env where env does not have the key yet.
  # Returns the keys it set (they came from the files, not the shell).
  def load!(core = CORE_DIR, env = ENV)
    settings(core).filter_map do |k, v|
      next if env.key?(k)
      env[k] = v
      k
    end
  end

  # One setting: the environment, then the files.
  def value(key, core = CORE_DIR, env = ENV)
    v = env[key]
    return v if v && !v.strip.empty?
    settings(core)[key]
  end

  # The files' contents, for fingerprints of what a build depends on.
  def contents(core = CORE_DIR)
    FILES.map { |f| p = File.join(core, f); File.exist?(p) ? File.read(p) : "" }.join("\n--\n")
  end
end
