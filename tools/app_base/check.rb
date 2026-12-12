#!/usr/bin/env ruby
# frozen_string_literal: true

# Do both app bases have every method sig/ promises? (doc/archive/app_base_unify B1)
#
# The app base is written twice: the mruby gem (lib/gems/picoruby-fmrb-app:
# its mrblib Ruby, the mrb_define_* of its C ports, and the glue the boundary
# generator writes for every %a{fmrb.boundary} method) and the Spinel base
# (main/ruby/spinel/fmrb_app_base_spinel.rb and the gem files that
# tools/spinel/gen_app_combined.rb splices in). A method added to one and
# forgotten in the other (present_window, 2026-12-11) is what this stops.
#
# For every class both bases define and sig/ declares, each public
# method sig/ gives it (instance and class side, `initialize` as `new`) must
# be found in both bases, whatever its visibility there. Names starting with
# `_` are left out (sig/README.md: internal). Only whether a method is there
# is checked, not what it does or returns. A difference meant to be there goes in allow.yml with its reason;
# an entry that no longer matches anything is an error too, so the list does
# not rot.
#
#   ruby tools/app_base/check.rb            # exit 1 on a gap or a stale entry
#   ruby tools/app_base/check.rb --verbose  # also list what was compared

require "prism"
require "yaml"
require_relative "../sig_coverage/sig_index" # sig/ read as the editor's database reads it
require_relative "../sig_coverage/impl_scan" # CImplScan: the gem's mrb_define_*

module AppBaseCheck
  ROOT = File.expand_path("../..", __dir__)
  GEM = File.join(ROOT, "lib/gems/picoruby-fmrb-app")
  SPINEL_DIR = File.join(ROOT, "main/ruby/spinel")
  COMBINER = File.join(ROOT, "tools/spinel/gen_app_combined.rb")
  BOUNDARY = "fmrb.boundary"
  # Not given by the base's own source: the boundary's generated glue
  # (mruby) is counted from sig/, the boundary's flat functions (Spinel) are
  # not methods of the classes. The Spinel methods tools/boundary/gen.rb
  # writes from sig/ (fmrb_gen/fmrb_boundary_wrap.rb) are read as a part.
  SKIP_PARTS = %w[fmrb_boundary_ffi.rb].freeze

  Found = Struct.new(:class_name, :name, :singleton)

  # Every method a Ruby file defines, whatever its visibility: a private
  # method is still there for the app's own code to call (the Spinel base
  # keeps draw_resize_mark under `private`, the gem does not), and which is
  # public is not what this check is about. def (self.x and class << self
  # included), attr_*, alias and alias_method; `initialize` counts as `new`.
  class RubyDefs < Prism::Visitor
    attr_reader :found

    def initialize
      super
      @names = []
      @singleton = [false]
      @found = []
    end

    def self.scan(files)
      errors = []
      found = files.flat_map do |path|
        result = Prism.parse(File.read(path, encoding: "UTF-8").scrub)
        errors << "#{path}: #{result.errors.first.message}" unless result.errors.empty?
        v = new
        v.visit(result.value)
        v.found
      end
      [found, errors]
    end

    def visit_class_node(node) = enter(node.constant_path) { super }
    def visit_module_node(node) = enter(node.constant_path) { super }

    def visit_singleton_class_node(node)
      return super unless node.expression.is_a?(Prism::SelfNode)

      @singleton.push(true)
      super
    ensure
      @singleton.pop if node.expression.is_a?(Prism::SelfNode)
    end

    def visit_def_node(node)
      return if @names.empty?

      name = node.name.to_s
      singleton = @singleton.last || node.receiver.is_a?(Prism::SelfNode)
      name, singleton = "new", true if name == "initialize" && !singleton
      add(name, singleton)
      # A def inside a def body is not a method of the class.
    end

    def visit_call_node(node)
      return super unless !@names.empty? && (node.receiver.nil? || node.receiver.is_a?(Prism::SelfNode))

      args = node.arguments&.arguments || []
      syms = args.filter_map { |a| a.unescaped if a.is_a?(Prism::SymbolNode) || a.is_a?(Prism::StringNode) }
      case node.name
      when :attr_reader, :attr_accessor then syms.each { |s| add(s, @singleton.last) }
      end
      case node.name
      when :attr_writer, :attr_accessor then syms.each { |s| add("#{s}=", @singleton.last) }
      when :alias_method then add(syms.first, @singleton.last) if syms.first
      end
      super
    end

    def visit_alias_method_node(node)
      add(node.new_name.unescaped, @singleton.last) if !@names.empty? && node.new_name.respond_to?(:unescaped)
    end

    private

    def enter(path)
      @names.push([@names.last, path.slice.delete_prefix("::")].compact.join("::"))
      @singleton.push(false)
      yield
    ensure
      @names.pop
      @singleton.pop
    end

    def add(name, singleton) = @found << Found.new(@names.last, name, singleton)
  end

  module_function

  def rel(path) = path.delete_prefix("#{ROOT}/")

  # Every Ruby file gen_app_combined.rb names (base, shared gem files, every
  # app's libs), read from the script so a part added there is seen here.
  def spinel_parts
    text = File.read(COMBINER)
    dirs = { "SPINEL_DIR" => SPINEL_DIR, "MRBLIB_DIR" => File.join(GEM, "mrblib") }
    text.scan(/File\.join\((SPINEL_DIR|MRBLIB_DIR),\s*((?:"[^"]+",\s*)*"[^"]+\.rb")\)/).map do |dir, names|
      File.join(dirs[dir], *names.scan(/"([^"]+)"/).flatten)
    end.uniq.reject { |p| SKIP_PARTS.include?(File.basename(p)) }
  end

  def mruby_ruby_files = Dir[File.join(GEM, "mrblib/*.rb")].sort
  def mruby_c_files = Dir[File.join(GEM, "{ports,src}/**/*.c")].sort

  # class name => { "#m" / ".m" => true }
  def table(methods)
    t = Hash.new { |h, k| h[k] = {} }
    methods.each { |m| t[m.class_name][(m.singleton ? "." : "#") + m.name] = true }
    t
  end

  def classes_defined(files)
    files.flat_map do |f|
      File.read(f).scan(/^\s*(?:class|module)\s+([A-Z]\w*(?:::[A-Z]\w*)*)/).flatten
    end.uniq
  end

  def run(argv)
    verbose = argv.include?("--verbose")
    sig = SigCoverage::SigIndex.from_dir(File.join(ROOT, "sig"))
    abort "sig/: #{sig.errors.join('; ')}" unless sig.errors.empty?

    parts = spinel_parts
    missing = parts.reject { |p| File.exist?(p) }
    abort "gen_app_combined.rb names missing files: #{missing.map { rel(_1) }.join(', ')}" unless missing.empty?

    spinel_defs, spinel_errors = RubyDefs.scan(parts)
    mruby_defs, mruby_errors = RubyDefs.scan(mruby_ruby_files)
    c_scan = SigCoverage::CImplScan.new(mruby_c_files, root: ROOT)
    errors = spinel_errors + mruby_errors
    abort "parse errors: #{errors.join('; ')}" unless errors.empty?

    spinel = table(spinel_defs)
    mruby = table(mruby_defs + c_scan.methods)

    allow_path = File.join(__dir__, "allow.yml")
    allow = (YAML.safe_load_file(allow_path) || []).to_h do |e|
      raise "#{rel(allow_path)}: entry without a reason: #{e.inspect}" if e["reason"].to_s.strip.empty?
      [[e["method"], e["missing_in"]], e["reason"]]
    end
    used = {}

    # The classes both bases define: Spinel's own foundation (Log, Machine,
    # GC, FmrbConst, MessagePack ...) has its mruby half in other gems.
    mruby_classes = classes_defined(mruby_ruby_files) | mruby.keys
    classes = (classes_defined(parts) & mruby_classes & sig.classes.keys).sort
    gaps = []
    compared = 0
    classes.each do |klass|
      boundary = sig.classes[klass].files.any? do |f|
        File.read(f).match?(/%a\{#{Regexp.escape(BOUNDARY)}\}\s*\n\s*(?:class|module)\s+#{Regexp.escape(klass)}\b/)
      end
      sig.own_methods(klass).each do |m|
        next if m.name.start_with?("_")

        key = (m.singleton ? "." : "#") + m.name
        compared += 1
        generated = boundary && !m.annotations.include?("fmrb.internal") && !m.annotations.include?("fmrb.hook")
        have = { "mruby" => generated || mruby[klass][key], "spinel" => spinel[klass][key] }
        have.each do |side, found|
          next if found

          name = "#{klass}#{key}"
          if allow.key?([name, side])
            used[[name, side]] = true
          else
            gaps << "#{name}: in sig/ (#{rel(m.file)}:#{m.line}) but not in the #{side} base"
          end
        end
      end
    end
    stale = allow.keys.reject { |k| used[k] }.map { |n, s| "#{n} (missing_in: #{s}): allowed but no longer missing" }

    puts "app_base:check: #{compared} sig methods of #{classes.size} classes " \
         "(#{classes.join(' ')}), #{used.size} allowed differences"
    if verbose
      allow.each { |(n, s), r| puts "  allowed #{n} not in #{s}: #{r}" }
    end
    problems = gaps + stale
    return 0 if problems.empty?

    puts problems.map { "  #{_1}" }
    puts "Add the method to the base that lacks it, or (when the difference is meant) " \
         "list it with its reason in #{rel(allow_path)}."
    1
  end
end

exit AppBaseCheck.run(ARGV) if $PROGRAM_NAME == __FILE__
