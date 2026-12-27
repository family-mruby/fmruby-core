#!/usr/bin/env ruby
# frozen_string_literal: true

# Boundary generator (doc/app_boundary W4a).
#
# Reads sig/*.rbs with the rbs gem. A class or module marked %a{fmrb.boundary}
# puts every method of its own on the app boundary, except the ones marked
# %a{fmrb.internal} (written in Ruby, or state an engine's object keeps) and
# the hooks marked %a{fmrb.hook} (what the app exports; listed, not called).
# A method marked %a{fmrb.ruby} is a boundary function for Ruby only (the
# firmware's own Ruby, e.g. the remote shell's FmrbFile.secret_path?): it has
# its C body and its flat declaration, the mruby gem method and the Spinel
# adaptor and ffi_func, but no Lua, MicroPython or wasm glue, no stand-in body,
# and no place in the SDK (the C header, boundary.json) or the ABI hash.
# Each boundary method becomes one flat C function by the fixed rules below,
# and the glue of every engine is written from that one table. The firmware
# calls it fmrb_bnd_<class>_<method> (its body and every engine's glue); a C
# app calls it fmrb_<class>_<method> (the SDK header, the wasm import
# "<class>_<method>"):
#
#   in the firmware, made on every build, not committed (R: with the Ruby-only functions)
#     components/fmrb_common/include/fmrb_gen/fmrb_boundary.h       R flat declarations, records
#     components/fmrb_common/include/fmrb_gen/fmrb_boundary_mrb.inc  R mruby gem methods
#     components/fmrb_common/include/fmrb_gen/fmrb_boundary_lua.inc    Lua methods
#     components/fmrb_common/include/fmrb_gen/fmrb_boundary_mp.inc     MicroPython _fmrb functions
#     components/fmrb_common/include/fmrb_gen/fmrb_boundary_py.h       MicroPython classes (Python source)
#     components/fmrb_common/include/fmrb_gen/fmrb_boundary_wasm.inc   WAMR raw natives
#     components/fmrb_common/include/fmrb_gen/fmrb_boundary_spx.inc  R Spinel adaptors (results as bytes)
#     components/fmrb_common/include/fmrb_gen/fmrb_boundary_stub.inc   stand-in bodies (wamr_poc host)
#     components/fmrb_common/include/fmrb_gen/fmrb_spx_records.h       the Spinel FFI shims' records (spx_records.rb)
#     main/ruby/spinel/fmrb_gen/fmrb_boundary_ffi.rb                 R Spinel ffi_func
#     main/ruby/spinel/fmrb_gen/fmrb_boundary_wrap.rb                R Spinel methods that only pass on
#     main/ruby/spinel/fmrb_gen/fmrb_kernel_records.rb                 the Spinel kernel's record readers
#   the SDK, committed (checked by --check)
#     sdk/c/fmrb_boundary.h                                            C header (the reference)
#     sdk/boundary.json                                                the boundary as data (below)
#
#   ruby tools/boundary/gen.rb            # write what changed
#   ruby tools/boundary/gen.rb --check    # fail when a committed product is stale
#   ruby tools/boundary/gen.rb --sdk DIR  # write the SDK repository's copies
#                                         # (family-mruby-sdk: boundary/boundary.json
#                                         # and c/fmrb_boundary.h, English only)
#
# boundary.json is what the SDK's own generator reads (family-mruby-sdk
# tools/gen_bindings.rb: one template per language, TinyGo first) and what its
# version tool compares with the last release (doc/wasm_apps W5). It holds
# every function as an app imports it (the wasm import name, the C parameters
# and their wasm types), the records, the choices and the hooks, with the
# English half of each description only: the SDK keeps its sources ASCII.
#
# The rules (doc/app_boundary/plan.md, "作るもの 2" and report/w4a.md 3):
#
#   receiver           instance method -> int32_t <class> first; singleton -> none.
#                      FmrbApp's instance methods take none either
#                      (NO_RECEIVER: the receiver is the calling app)
#   name=              a setter is set_<name> in C and the other languages
#   Integer / intN...  int32_t, or the alias's width (sig/fmrb_types.rbs)
#   bool               int32_t 0 / 1
#   Float / floatN     double / float
#   String / bin       pointer and length (const char * / const uint8_t *, int32_t)
#   :a | :b            int32_t, the literal's index (FMRB_<CLASS>_<METHOD>_<ARG>_<A>)
#   record alias       const pointer to a packed struct (fmrb_<class>_<name>_t)
#   Array[record|int]  pointer and count
#   returns self       int32_t status; the glue gives back the receiver
#   name?              a predicate is the name without ? outside Ruby
#   returns Integer    int32_t, 0 or more; negative is an error
#   returns int64      int64_t, 0 or more; negative is an error (a clock in us)
#   returns bool       int32_t 1 / 0; negative is an error
#   returns record(?)  a pointer to the caller's struct; 1 filled, 0 none (nil)
#   returns String/bin the caller's buffer and its size; returns the full
#                      length (as snprintf does), negative on error
#   returns X? (Integer, int64, String, bin)
#                      FMRB_BOUNDARY_NONE (-3) for nil, else as X
#   errors             -1 failed, -2 bad argument (ArgumentError / ValueError)
#   hooks              %a{fmrb.hook}: what the app exports and the shell calls;
#                      the C header gives their prototypes (a record they take
#                      may hold a Symbol choice, an int32 there)
#
# A method with optional, rest or keyword arguments is not a boundary function:
# its wrapper is marked internal and the simple form is written next to it
# with "_raw" after the name. A wrapper is each engine's Ruby, with one
# exception the tool need not know: mruby's FmrbGfx#present is a C method of
# the gem (gfx.c), called every frame. A boundary method needs its C body: the tool
# looks for the definition of every flat function (fmrb_bnd_...) in main/app/fmrb_boundary_*.c
# and stops, naming the method, when one is missing (a method written in Ruby
# must be marked internal instead).

require 'rbs'
require 'erb'
require 'digest'
require 'fileutils'
require 'json'

ROOT = File.expand_path('../..', __dir__)
SIG_DIR = File.join(ROOT, 'sig')
TEMPLATE_DIR = File.join(__dir__, 'templates')
BODY_GLOB = File.join(ROOT, 'main/app/fmrb_boundary_*.c')
MARK_CLASS = 'fmrb.boundary'
MARK_INTERNAL = 'fmrb.internal'
MARK_HOOK = 'fmrb.hook'
MARK_RUBY = 'fmrb.ruby'

# Classes whose instance methods take no receiver number: the receiver is the
# app that calls (doc/app_boundary/plan.md, "FmrbApp のインスタンスメソッドと
# モジュールの関数は、番号なし"). FmrbAudio takes one, as FmrbGfx does
# (decided after W4b-2): its body reads none yet.
NO_RECEIVER = %w[FmrbApp].freeze

FW_DIR = File.join(ROOT, 'components/fmrb_common/include/fmrb_gen')
OUTPUTS = {
  'fmrb_boundary.h.erb' => File.join(FW_DIR, 'fmrb_boundary.h'),
  'fmrb_boundary_mrb.inc.erb' => File.join(FW_DIR, 'fmrb_boundary_mrb.inc'),
  'fmrb_boundary_lua.inc.erb' => File.join(FW_DIR, 'fmrb_boundary_lua.inc'),
  'fmrb_boundary_mp.inc.erb' => File.join(FW_DIR, 'fmrb_boundary_mp.inc'),
  'fmrb_boundary_py.h.erb' => File.join(FW_DIR, 'fmrb_boundary_py.h'),
  'fmrb_boundary_wasm.inc.erb' => File.join(FW_DIR, 'fmrb_boundary_wasm.inc'),
  'fmrb_boundary_spx.inc.erb' => File.join(FW_DIR, 'fmrb_boundary_spx.inc'),
  'fmrb_boundary_stub.inc.erb' => File.join(FW_DIR, 'fmrb_boundary_stub.inc'),
  'fmrb_boundary_ffi.rb.erb' => File.join(ROOT, 'main/ruby/spinel/fmrb_gen/fmrb_boundary_ffi.rb'),
  'fmrb_boundary_wrap.rb.erb' => File.join(ROOT, 'main/ruby/spinel/fmrb_gen/fmrb_boundary_wrap.rb'),
  'fmrb_spx_records.h.erb' => File.join(FW_DIR, 'fmrb_spx_records.h'),
  'fmrb_kernel_records.rb.erb' => File.join(ROOT, 'main/ruby/spinel/fmrb_gen/fmrb_kernel_records.rb')
}.freeze
# The templates that get the Ruby-only functions too (MARK_RUBY); the rest of
# OUTPUTS, SDK_OUTPUTS, the manifest and the ABI hash leave them out.
RUBY_TEMPLATES = %w[fmrb_boundary.h.erb fmrb_boundary_mrb.inc.erb fmrb_boundary_spx.inc.erb
                    fmrb_boundary_ffi.rb.erb fmrb_boundary_wrap.rb.erb].freeze
SDK_OUTPUTS = {
  'sdk_c.h.erb' => File.join(ROOT, 'sdk/c/fmrb_boundary.h')
}.freeze
MANIFEST = File.join(ROOT, 'sdk/boundary.json')

# MicroPython's qstr table is a committed product of rake micropython:gen
# (components/micropython/mp_embed). A name the generated module uses and the
# table lacks compiles to nothing that works, so --check reads it.
MP_QSTR_TABLE = File.join(ROOT, 'components/micropython/mp_embed/genhdr/qstrdefs.generated.h')

# ---------------------------------------------------------------- types

# The width aliases of sig/fmrb_types.rbs, told apart by name (decision 10).
INT_WIDTHS = {
  'int8' => ['int8_t', -0x80, 0x7f], 'int16' => ['int16_t', -0x8000, 0x7fff],
  'int32' => ['int32_t', -0x80000000, 0x7fffffff],
  'int64' => ['int64_t', -0x8000000000000000, 0x7fffffffffffffff],
  'uint8' => ['uint8_t', 0, 0xff], 'uint16' => ['uint16_t', 0, 0xffff],
  'uint32' => ['uint32_t', 0, 0xffffffff], 'uint64' => ['uint64_t', 0, 0xffffffffffffffff]
}.freeze
FLOAT_WIDTHS = { 'float32' => 'float', 'float64' => 'double' }.freeze
ALIAS_BASE = INT_WIDTHS.keys.to_h { |k| [k, 'Integer'] }
                       .merge(FLOAT_WIDTHS.keys.to_h { |k| [k, 'Float'] }, 'bin' => 'String').freeze

# kind: :int :bool :float :str :bin :choice :record :array
Ty = Struct.new(:kind, :ctype, :min, :max, :values, :record, :elem, :optional, keyword_init: true) do
  def int? = kind == :int
  def wide? = int? && %w[int64_t uint64_t uint32_t].include?(ctype)
  def to_s = (kind == :record ? record.name : kind.to_s)
end
Field = Struct.new(:name, :ty)
# cname is the firmware's own name of the record (fmrb_bnd_<class>_<name>_t),
# api_cname what a C app sees (fmrb_<class>_<name>_t, the SDK header).
Rec = Struct.new(:name, :klass, :cname, :api_cname, :fields) do
  def size = fields.sum { |f| FIELD_SIZE.fetch(f.ty.ctype) }
end
FIELD_SIZE = { 'int8_t' => 1, 'uint8_t' => 1, 'int16_t' => 2, 'uint16_t' => 2, 'int32_t' => 4,
               'uint32_t' => 4, 'int64_t' => 8, 'uint64_t' => 8, 'float' => 4, 'double' => 8 }.freeze

Param = Struct.new(:name, :ty)
# flat is the firmware's own name of the function (fmrb_bnd_<class>_<method>:
# the body in main/app/fmrb_boundary_*.c and every engine's glue), api the
# name a C app calls it by (fmrb_<class>_<method>: the SDK header, and the
# wasm import "<class>_<method>"). A C app is linked apart from the firmware
# (inside WAMR), so only the firmware's names share a namespace with the
# firmware's own API (decided 2026-11-15, doc/app_boundary/plan.md).
Func = Struct.new(:klass, :method, :prefix, :flat, :api, :import_name, :recv, :params, :ret,
                  :doc_ja, :doc_en, :singleton, :name, :ruby_only, keyword_init: true) do
  # ret: :self, :void, or a Ty (:int, :bool, :choice, :record, :str, :bin)
  # name: the method's name in C and the languages without setters
  # (main_volume= -> set_main_volume); method is Ruby's.
  def returns_self? = ret == :self
  # The C type of the result: int32_t (a value or a status), int64_t for int64.
  def ret_ctype = ret.is_a?(Ty) && ret.ctype == 'int64_t' ? 'int64_t' : 'int32_t'
  def wide_ret? = ret_ctype == 'int64_t'
  # An instance method, with or without a receiver number: the languages
  # with objects still call it on one (self is skipped when there is none).
  def instance? = !singleton
  def returns_record? = ret.is_a?(Ty) && ret.kind == :record
  def returns_bytes? = ret.is_a?(Ty) && %i[str bin].include?(ret.kind)
  # A result that may be nil and is not a record: FMRB_BOUNDARY_NONE for nil.
  def nilable? = ret.is_a?(Ty) && ret.optional && ret.kind != :record
  def raw? = name.end_with?('_raw')
  def recv_param = recv ? [['int32_t', recv]] : []

  # The flat function's C parameters, in order: [[ctype, name], ...]; with
  # api: true, the record types by the names a C app sees.
  def c_params(api: false)
    ps = recv_param.dup
    params.each { |p| ps.concat(C.params_of(p.ty, p.name, api: api)) }
    if returns_record?
      ps << ["#{api ? ret.record.api_cname : ret.record.cname} *", 'out']
    elsif returns_bytes?
      ps << [ret.kind == :bin ? 'uint8_t *' : 'char *', 'out'] << %w[int32_t out_size]
    end
    ps
  end

  def c_args(api: false) = c_params(api: api).map { |t, n| t.end_with?('*') ? "#{t}#{n}" : "#{t} #{n}" }.join(', ')

  # The number of one Symbol choice of an argument: FMRB_BND_GFX_SET_FONT_RAW_FAMILY_JA
  # in the firmware, FMRB_GFX_SET_FONT_RAW_FAMILY_JA for a C app.
  def choice_const(param, value, api: false) = "#{api ? self.api : flat}_#{param.name}_#{value}".upcase
  def ruby_sig = "#{klass}#{singleton ? '.' : '#'}#{method}(#{params.map(&:name).join(', ')})"
end
# A hook is what the app exports and the shell calls (fmrb_app_shell.h): the
# C header gives its prototype. params as a function's; ret :void or an int32
# (on_update: the ms until the next call, negative for the default).
Hook = Struct.new(:klass, :method, :params, :ret, :doc_ja, :doc_en, keyword_init: true) do
  def c_args = params.flat_map { |p| C.params_of(p.ty, p.name, api: true) }.map { |t, n| t.end_with?('*') ? "#{t}#{n}" : "#{t} #{n}" }.join(', ')
end
# The hooks whose Ruby result the shell reads, and what it means in C (the
# sig keeps Ruby's void, which is what the editor checks an app against).
HOOK_RESULTS = { 'on_update' => 'int32_t' }.freeze

module C
  module_function

  def params_of(ty, name, api: false)
    rec = ->(r) { api ? r.api_cname : r.cname }
    case ty.kind
    when :int, :choice then [[ty.ctype, name]]
    when :bool then [['int32_t', name]]
    when :float then [[ty.ctype, name]]
    when :str then [['const char *', name], ['int32_t', "#{name}_len"]]
    when :bin then [['const uint8_t *', name], ['int32_t', "#{name}_len"]]
    when :record then [["const #{rec.(ty.record)} *", name]]
    when :array then [["const #{ty.elem.kind == :record ? rec.(ty.elem.record) : ty.elem.ctype} *", name],
                      ['int32_t', "#{name}_count"]]
    end
  end
end

# The class's short name: FmrbGfx -> gfx, the prefix of every flat name.
def short_name(klass)
  klass.sub(/\AFmrb/, '').gsub(/([a-z0-9])([A-Z])/, '\1_\2').downcase
end

# "ja <<en>> en" -> [ja, en]; one language only -> the same text twice.
def split_summary(comment)
  first = comment.to_s.lines.first.to_s.strip
  ja, en = first.split('<<en>>', 2).map(&:strip)
  [ja, en || ja]
end

class Collector
  attr_reader :funcs, :hooks, :records, :hook_records

  def initialize
    @funcs = []
    @hooks = []
    @records = {}   # "Klass::name" / "name" -> Rec (filled lazily)
    @hook_records = {} # the records only a hook takes (the C header only)
    @aliases = {}   # same keys -> RBS type
  end

  def run
    decls_by_file = Dir[File.join(SIG_DIR, '*.rbs')].sort.map do |path|
      _, _, decls = RBS::Parser.parse_signature(RBS::Buffer.new(name: path, content: File.read(path)))
      [path, decls]
    end
    decls_by_file.each { |_, decls| gather_aliases(decls, nil) }
    check_width_aliases
    decls_by_file.each do |path, decls|
      decls.each { |d| visit(path, d) if d.respond_to?(:members) }
    end
    abort "no class in #{SIG_DIR} carries %a{#{MARK_CLASS}}" if @funcs.empty?
    check_bodies
    check_raw_names
    check_names
    @hook_records.reject! { |k, _| @records.key?(k) }
    self
  end

  private

  def gather_aliases(decls, klass)
    decls.each do |d|
      case d
      when RBS::AST::Declarations::TypeAlias
        @aliases[[klass, d.name.to_s].compact.join('::')] = d.type
      when RBS::AST::Declarations::Class, RBS::AST::Declarations::Module
        gather_aliases(d.members, d.name.to_s)
      end
    end
  end

  def check_width_aliases
    ALIAS_BASE.each do |name, base|
      t = @aliases[name]
      abort "sig: the width alias #{name} (= #{base}) is missing (sig/fmrb_types.rbs)" unless t
      abort "sig: #{name} must be #{base}, not #{t}" unless t.to_s == base
    end
  end

  def marks(node) = node.annotations.map(&:string)

  def visit(path, decl)
    klass = decl.name.to_s
    on_class = marks(decl).include?(MARK_CLASS)
    decl.members.each do |m|
      next unless m.is_a?(RBS::AST::Members::MethodDefinition)

      where = "#{File.basename(path)}: #{klass}#{m.kind == :singleton ? '.' : '#'}#{m.name}"
      ms = marks(m)
      if ms.include?(MARK_CLASS)
        abort "#{where}: %a{#{MARK_CLASS}} goes on the class, not on a method " \
              '(doc/app_boundary/plan.md, W4a decisions)'
      end
      next unless on_class
      if ms.include?(MARK_RUBY) && (ms & [MARK_INTERNAL, MARK_HOOK]).any?
        abort "#{where}: %a{#{MARK_RUBY}} is a boundary function for Ruby only; " \
              "it goes with neither %a{#{MARK_INTERNAL}} nor %a{#{MARK_HOOK}}"
      end
      next if ms.include?(MARK_INTERNAL)

      ja, en = split_summary(m.comment&.string)
      if ms.include?(MARK_HOOK)
        @hooks << build_hook(where, klass, m, ja, en)
        next
      end
      f = build_func(where, klass, m, ja, en)
      f.ruby_only = ms.include?(MARK_RUBY)
      @funcs << f
    end
  end

  def build_hook(where, klass, m, ja, en)
    abort "#{where}: one signature only (no overloads)" unless m.overloads.size == 1
    fn = m.overloads.first.method_type.type
    params = fn.required_positionals.map do |p|
      abort "#{where}: every argument needs a name" unless p.name
      Param.new(p.name.to_s, value_type(p.type, klass, "#{where} (#{p.name})", records: @hook_records))
    end
    Hook.new(klass: klass, method: m.name.to_s, params: params, ret: HOOK_RESULTS.fetch(m.name.to_s, 'void'),
             doc_ja: ja, doc_en: en)
  end

  def build_func(where, klass, m, ja, en)
    abort "#{where}: one signature only (no overloads)" unless m.overloads.size == 1
    fn = m.overloads.first.method_type.type
    unless fn.optional_positionals.empty? && fn.rest_positionals.nil? && fn.trailing_positionals.empty? &&
           fn.required_keywords.empty? && fn.optional_keywords.empty? && fn.rest_keywords.nil?
      abort "#{where}: a boundary function takes required positional arguments only; " \
            "mark this one #{MARK_INTERNAL} and write its simple form as #{m.name}_raw"
    end
    abort "#{where}: a block is not a boundary argument" if m.overloads.first.method_type.block
    singleton = m.kind == :singleton
    prefix = short_name(klass)
    # A setter (main_volume=) is set_main_volume in C and the other languages,
    # a predicate (exist?) is the name without its ? (as MicroPython's prelude
    # spells them, ev_ctrl).
    name = m.name.to_s.end_with?('=') ? "set_#{m.name.to_s.delete_suffix('=')}" : m.name.to_s.delete_suffix('?')
    abort "#{where}: a method name of the boundary is letters, digits and _ (or a setter)" unless name.match?(/\A[a-z_][a-z0-9_]*\z/)
    params = fn.required_positionals.map do |p|
      abort "#{where}: every argument needs a name" unless p.name
      Param.new(p.name.to_s, arg_type(p.type, klass, "#{where} (#{p.name})"))
    end
    names = params.map(&:name)
    abort "#{where}: an argument may not be called #{prefix}, out or out_size" if (names & [prefix, 'out', 'out_size']).any?
    Func.new(klass: klass, method: m.name.to_s, name: name, prefix: prefix,
             flat: "fmrb_bnd_#{prefix}_#{name}", api: "fmrb_#{prefix}_#{name}",
             import_name: "#{prefix}_#{name}",
             recv: singleton || NO_RECEIVER.include?(klass) ? nil : prefix, params: params,
             ret: ret_type(fn.return_type, klass, where), doc_ja: ja, doc_en: en, singleton: singleton)
  end

  def lookup_alias(name, klass)
    key = [klass, name].compact.join('::')
    return [key, @aliases[key]] if @aliases.key?(key)
    return [name, @aliases[name]] if @aliases.key?(name)

    [nil, nil]
  end

  # The type of one value: an argument, a record field, an array element.
  def value_type(t, klass, where, in_record: false, records: @records)
    case t
    when RBS::Types::Bases::Bool
      Ty.new(kind: :bool, ctype: in_record ? 'uint8_t' : 'int32_t')
    when RBS::Types::ClassInstance
      case t.name.to_s.delete_prefix('::')
      when 'Integer' then Ty.new(kind: :int, ctype: 'int32_t', min: -0x80000000, max: 0x7fffffff)
      when 'Float' then Ty.new(kind: :float, ctype: 'double')
      when 'String'
        abort "#{where}: a String inside a record has no fixed width" if in_record
        Ty.new(kind: :str)
      when 'Array'
        abort "#{where}: an array inside a record has no fixed width" if in_record
        elem_t = t.args.first or abort "#{where}: write the element type (Array[...])"
        elem = value_type(elem_t, klass, where, in_record: true, records: records)
        abort "#{where}: Array[#{elem_t}] is not handled (records or fixed-width integers)" unless %i[record int].include?(elem.kind)
        Ty.new(kind: :array, elem: elem)
      else
        abort "#{where}: type #{t} is not handled by the boundary rules"
      end
    when RBS::Types::Alias
      name = t.name.to_s.delete_prefix('::')
      if INT_WIDTHS.key?(name)
        c, lo, hi = INT_WIDTHS[name]
        return Ty.new(kind: :int, ctype: c, min: lo, max: hi)
      end
      return Ty.new(kind: :float, ctype: FLOAT_WIDTHS[name]) if FLOAT_WIDTHS.key?(name)
      if name == 'bin'
        abort "#{where}: bin inside a record has no fixed width" if in_record
        return Ty.new(kind: :bin)
      end
      key, target = lookup_alias(name, klass)
      abort "#{where}: type alias #{name} is not defined" unless target
      return Ty.new(kind: :record, record: record_of(key, target, klass, where, records)) if target.is_a?(RBS::Types::Record)

      value_type(target, klass, where, in_record: in_record, records: records)
    when RBS::Types::Union
      vals = t.types.map { |x| x.is_a?(RBS::Types::Literal) && x.literal.is_a?(Symbol) ? x.literal : nil }
      abort "#{where}: a union is handled only as a choice of Symbols (:a | :b)" if vals.include?(nil)
      Ty.new(kind: :choice, ctype: 'int32_t', values: vals.map(&:to_s))
    else
      abort "#{where}: type #{t} is not handled by the boundary rules"
    end
  end

  # A record a function takes or gives has fixed-width numbers only; one only
  # a hook takes (the event) may also have a Symbol choice, an int32 in C.
  def record_of(key, rtype, klass, where, records = @records)
    records[key] ||= begin
      owner = key.include?('::') ? key.split('::').first : klass
      name = key.split('::').last
      if rtype.respond_to?(:optional_fields) && !rtype.optional_fields.empty?
        abort "#{where}: record #{name} has optional fields; a record has every field"
      end
      fields = rtype.fields.map do |fname, ft|
        ty = value_type(ft, owner, "#{where} (#{name}.#{fname})", in_record: true, records: records)
        kinds = records.equal?(@records) ? %i[int bool float] : %i[int bool float choice]
        abort "#{where}: record #{name}.#{fname}: #{ft} is not a fixed-width value" unless kinds.include?(ty.kind)
        Field.new(fname.to_s, ty)
      end
      Rec.new(name, owner, "fmrb_bnd_#{short_name(owner)}_#{name}_t", "fmrb_#{short_name(owner)}_#{name}_t", fields)
    end
  end

  def arg_type(t, klass, where)
    abort "#{where}: an argument cannot be nil (#{t}); use a value that means none" if t.is_a?(RBS::Types::Optional)
    value_type(t, klass, where)
  end

  def ret_type(t, klass, where)
    return :self if t.to_s == klass || t.is_a?(RBS::Types::Bases::Self) || t.is_a?(RBS::Types::Bases::Instance)
    return :void if t.is_a?(RBS::Types::Bases::Void) || t.is_a?(RBS::Types::Bases::Nil)

    optional = t.is_a?(RBS::Types::Optional)
    ty = value_type(optional ? t.type : t, klass, where)
    case ty.kind
    when :record, :int, :str, :bin
      ty.optional = optional
      abort "#{where}: an Integer result is int32 or int64 (#{t})" if ty.int? && !%w[int32_t int64_t].include?(ty.ctype)
    when :bool, :choice
      abort "#{where}: a #{ty.kind} result cannot be nil (#{t})" if optional
    else
      abort "#{where}: result type #{t} is not handled by the boundary rules"
    end
    ty
  end

  # Every flat function needs its C body in main/app/fmrb_boundary_*.c.
  def check_bodies
    src = Dir[BODY_GLOB].sort.map { |p| File.read(p) }.join("\n")
    missing = @funcs.reject { |f| src.match?(/^#{f.ret_ctype}\s+#{f.flat}\s*\(/) }
    return if missing.empty?

    abort "boundary: no C body for #{missing.map(&:ruby_sig).join(', ')} in main/app/fmrb_boundary_*.c. " \
          "A method written in Ruby (or state the object keeps) is marked %a{#{MARK_INTERNAL}}."
  end

  # One name per class in C and the other languages (exist? and exist would
  # both be fmrb_..._exist).
  def check_names
    @funcs.group_by { |f| [f.klass, f.singleton] }.each_value do |fs|
      fs.group_by(&:name).each do |name, same|
        abort "#{same.map(&:ruby_sig).join(' and ')}: both are #{name} outside Ruby" if same.size > 1
      end
    end
  end

  # A _raw method is the simple form of a wrapper: the wrapper is in the same
  # class (and not on the boundary itself).
  def check_raw_names
    by_class = @funcs.group_by(&:klass)
    @funcs.select(&:raw?).each do |f|
      base = f.name.delete_suffix('_raw')
      if by_class[f.klass].any? { |g| g.name == base }
        abort "#{f.ruby_sig}: #{base} is on the boundary too; a _raw method stands for a wrapper " \
              "(mark #{base} #{MARK_INTERNAL})"
      end
    end
  end
end

# ---------------------------------------------------------------- Spinel wrappers

# The Spinel base's methods that only hand their arguments to the flat
# function (doc/archive/app_base_unify B3). mruby's are the C methods of
# fmrb_boundary_mrb.inc already; Spinel's are Ruby over FmrbBoundary, written
# here by one rule per type, so neither base writes them by hand:
#
#   receiver        FmrbGfx's @d (its canvas number), FmrbAudio's 0; none for
#                   FmrbApp and the class methods (SPINEL_RECV)
#   Integer         as it is
#   Float           x * 1.0 (an Integer the caller passes becomes a double)
#   bool            x ? 1 : 0
#   String / bin    the String and its bytesize; FmrbGfx's go through to_s
#                   first (SPINEL_TO_S: text to draw may be any object)
#   returns self    the call, then self
#   returns void    the call, then nil
#   returns Integer the call (Integer?: nil when negative)
#   returns bool    the call == 1
#   returns String  the adaptor's bytes, to_s
#
# A %a{fmrb.ruby} function (the firmware's mruby Ruby, the remote shell) is not
# written: no Spinel app calls it, and a method more is a name more in every
# Spinel program's symbol table.
# A method is written only for a class the Spinel base defines, and only when
# no Ruby the Spinel programs take in defines it (tools/spinel/gen_app_combined.rb's
# parts, read as tools/app_base/check.rb reads them): a method with Ruby of its
# own (state the object keeps, a record or a Symbol choice to pack or unpack, a
# result to mend) is written by hand and wins. One written by hand exactly as
# the rule writes it is an error, so the hand-written copies do not grow back.
SPINEL_RECV = { 'FmrbGfx' => '@d', 'FmrbAudio' => '0' }.freeze
SPINEL_TO_S = %w[FmrbGfx].freeze
SPINEL_WRAP_OUT = OUTPUTS.fetch('fmrb_boundary_wrap.rb.erb')
SPINEL_LOCALS = %w[s d].freeze

# [lines of the method's body] by the rule, or nil when the rule does not
# cover the method (it is then written by hand).
def spinel_wrap_body(f)
  return nil unless %i[self void].include?(f.ret) ||
                    (f.ret.is_a?(Ty) && (f.ret.kind == :int || f.ret.kind == :bool ||
                                         (f.ret.kind == :str && !f.ret.optional) ||
                                         (f.returns_record? && spinel_record_reads(f.ret.record))))
  pre = []
  args = []
  if f.recv
    recv = SPINEL_RECV[f.klass] or return nil
    args << recv
  end
  locals = SPINEL_LOCALS.dup
  f.params.each do |p|
    case p.ty.kind
    when :int then args << p.name
    when :float then args << "#{p.name} * 1.0"
    when :bool then args << "#{p.name} ? 1 : 0"
    when :str, :bin
      v = p.name
      if SPINEL_TO_S.include?(f.klass)
        v = locals.shift or return nil
        pre << "#{v} = #{p.name}.to_s"
      end
      args << v << "#{v}.bytesize"
    else return nil
    end
  end
  call = "FmrbBoundary.#{f.returns_bytes? || f.returns_record? ? "fmrb_spx_b_#{f.import_name}" : f.flat}"
  call += "(#{args.join(', ')})" unless args.empty?
  return pre + spinel_record_body(call, f.ret.record.size, spinel_record_reads(f.ret.record), nilable: f.ret.optional) if f.returns_record?

  body = case f.ret
         when :self then [call, 'self']
         when :void then [call, 'nil']
         else
           case f.ret.kind
           when :bool then ["#{call} == 1"]
           when :str then ["#{call}.to_s"]
           else f.nilable? ? ["n = #{call}", 'return nil if n < 0', 'n'] : [call]
           end
         end
  pre + body
end

# Records (doc/archive/app_base_unify B5). The adaptor (fmrb_spx_b_*, or a function
# of the Spinel FFI shim for tools/boundary/spx_records.rb's) gives the packed
# record as bytes; the method reads each field at its offset, as the base read
# them by hand:
#
#   uint8 / bool    buf.getbyte(off) / buf.getbyte(off) != 0
#   (u)int16, (u)int32
#                   SpxBytes.u16 / i16 / u32 / i32(buf, off)
#   a name          SpxBytes.read_name(buf, off, width) (spx_records.rb only)
#   record?         nil when the bytes are shorter than the record (the
#                   adaptor gives "" for none); a record without ? reads them
#                   as they are
#   a list          N records one after another, read in a while loop
#
# A record with a field of another kind (a float) is written by hand.
SPINEL_READ = { 'uint8_t' => nil, 'uint16_t' => 'u16', 'int16_t' => 'i16', 'uint32_t' => 'u32',
                'int32_t' => 'i32' }.freeze

# [[name, offset, size, expr-with-%s-for-offset], ...] of a sig record, or nil.
def spinel_record_reads(rec)
  off = 0
  rec.fields.map do |fl|
    size = FIELD_SIZE.fetch(fl.ty.ctype)
    expr = if fl.ty.kind == :bool && fl.ty.ctype == 'uint8_t' then 'buf.getbyte(%s) != 0'
           elsif fl.ty.kind == :int && SPINEL_READ.key?(fl.ty.ctype)
             (m = SPINEL_READ[fl.ty.ctype]) ? "SpxBytes.#{m}(buf, %s)" : 'buf.getbyte(%s)'
           else
             return nil
           end
    r = [fl.name, off, expr]
    off += size
    r
  end
end

# The lines of a reader's body: the call into buf, the nil check, the Hash
# (or the loop making the Array of them).
def spinel_record_body(call, size, reads, nilable: false, list: false, locals: [], guards: [])
  at = ->(expr, off) { expr.include?('%s') ? format(expr, off) : expr }
  hash = lambda do |base, indent|
    ["#{indent}{"] +
      reads.map { |name, off, expr| "#{indent}  #{name}: #{at.call(expr, base ? "#{base} + #{off}" : off.to_s)}," } +
      ["#{indent}}"]
  end
  local_lines = lambda do |base, indent|
    locals.map { |v, off, expr| "#{indent}#{v} = #{at.call(expr, base ? "#{base} + #{off}" : off.to_s)}" }
  end
  lines = ["buf = #{call}"]
  if list
    lines << "count = buf.bytesize / #{size}" << 'list = []' << 'i = 0' << 'while i < count' <<
      "  b = i * #{size}"
    lines.concat(local_lines.call('b', '  '))
    h = hash.call('b', '  ')
    h[0] = "  list << {"
    lines.concat(h) << '  i += 1' << 'end' << 'list'
  else
    if nilable
      lines << "return nil if buf.bytesize < #{size}" +
               guards.map { |off| " || buf.getbyte(#{off}) == 0" }.join
    end
    lines.concat(local_lines.call(nil, ''))
    lines.concat(hash.call(nil, ''))
  end
  lines
end

# tools/boundary/spx_records.rb: each field's C type, size and Spinel read.
SPX_FIELD = { u8: ['uint8_t', 1, 'buf.getbyte(%s)'], u16: ['uint16_t', 2, 'SpxBytes.u16(buf, %s)'],
              u32: ['uint32_t', 4, 'SpxBytes.u32(buf, %s)'], i16: ['int16_t', 2, 'SpxBytes.i16(buf, %s)'],
              i32: ['int32_t', 4, 'SpxBytes.i32(buf, %s)'], bool: ['uint8_t', 1, 'buf.getbyte(%s) != 0'] }.freeze
SpxRec = Struct.new(:klass, :singleton, :head, :name, :ctype, :size, :c_fields, :reads, :spec, :locals, :guards,
                    :defines)

# SPX_RECORDS (the app shim's), or SPX_KERNEL_RECORDS (the kernel's, B7).
def spx_records(which = :app)
  require_relative 'spx_records'
  (which == :kernel ? SPX_KERNEL_RECORDS : SPX_RECORDS).map do |spec|
    m = spec[:method].match(/\A(\w+)([.#])(\w+)(\(.*\))?\z/) or abort "spx_records.rb: #{spec[:method]}?"
    off = 0
    c_fields = []
    reads = []
    locals = []
    guards = []
    defines = []
    spec[:fields].each_with_index do |(name, kind, width), i|
      opts = width.is_a?(Hash) ? width : {}
      width = nil if width.is_a?(Hash)
      case kind
      when :name
        c_fields << "char #{name}[#{width}]"
        reads << [name, off, "SpxBytes.read_name(buf, %s, #{width})"]
        off += width
      when :pad
        c_fields << "uint8_t _pad#{i}[#{width}]"
        off += width
      when :bits
        c_fields << "uint8_t #{name}"
        locals << [name, off, 'buf.getbyte(%s)']
        opts.fetch(:bits).each do |key, mask|
          reads << [key, off, format("(#{name} & 0x%02X) != 0", mask)]
          defines << [format('%s_%s', opts.fetch(:cflag), key.to_s.upcase), format('0x%02X', mask)]
        end
        off += 1
      else
        ct, size, expr = SPX_FIELD.fetch(kind) { abort "spx_records.rb: #{spec[:method]}: #{kind}?" }
        c_fields << "#{ct} #{name}"
        expr = "#{opts[:conv]}(#{expr})" if opts[:conv]
        if opts[:guard]
          abort "spx_records.rb: #{spec[:method]}: guard #{name} without nil: true" unless spec[:nil] && kind == :u8
          guards << off
        elsif opts[:local]
          locals << [opts[:local], off, expr]
          reads << [name, off, opts.fetch(:expr)]
        else
          reads << [name, off, expr]
        end
        off += size
      end
    end
    SpxRec.new(m[1], m[2] == '.', "def #{m[2] == '.' ? 'self.' : ''}#{m[3]}#{m[4]}", m[3], spec[:ctype], off,
               c_fields, reads, spec, locals, guards, defines)
  end
end

def spx_record_body(r)
  (r.spec[:pre] || []) + spinel_record_body(r.spec[:call], r.size, r.reads, nilable: r.spec[:nil], list: r.spec[:list],
                                                                           locals: r.locals, guards: r.guards)
end

# tools/boundary/spx_records.rb's SPX_PASS (doc/archive/app_base_unify B6): [klass,
# singleton, head, name, body lines] of each method that passes its arguments
# on to the FFI shim or always gives one answer.
SPX_PASS_RET = { value: nil, nil: 'nil', nonzero: '%s != 0', one: '%s == 1' }.freeze
SpxPass = Struct.new(:klass, :singleton, :head, :name, :body)

def spx_pass
  require_relative 'spx_records'
  SPX_PASS.map do |spec|
    m = spec[:method].match(/\A(\w+)([.#])(\w+\??)(?:\((.*)\))?\z/) or abort "spx_records.rb: #{spec[:method]}?"
    head = "def #{m[2] == '.' ? 'self.' : ''}#{m[3]}#{m[4] ? "(#{m[4]})" : ''}"
    params = (m[4] || '').split(',').map { |a| a.strip.split(/\s*=/).first }
    unknown = ((spec[:bool] || []) + (spec[:str] || {}).keys).map(&:to_s) - params
    abort "spx_records.rb: #{spec[:method]}: no parameter #{unknown.join(', ')}" unless unknown.empty?
    body = if spec.key?(:const)
             abort "spx_records.rb: #{spec[:method]}: const with call or ret" if spec[:call] || spec[:ret]
             [spec[:const]]
           else
             pre = []
             args = params.flat_map do |a|
               if (spec[:bool] || []).include?(a.to_sym) then ["#{a} ? 1 : 0"]
               elsif (v = (spec[:str] || {})[a.to_sym])
                 pre << "#{v} = #{a}.to_s"
                 [v, "#{v}.bytesize"]
               else [a]
               end
             end
             call = "FmrbSpxApp.#{spec[:call] || "fmrb_spx_app_#{m[3]}"}"
             call += "(#{args.join(', ')})" unless args.empty?
             ret = SPX_PASS_RET.fetch(spec[:ret] || :value) { abort "spx_records.rb: #{spec[:method]}: ret?" }
             pre + if ret.nil? then [call]
                   elsif ret == 'nil' then [call, 'nil']
                   else [format(ret, call)]
                   end
           end
    SpxPass.new(m[1], m[2] == '.', head, m[3], body)
  end
end

# The Spinel programs' Ruby (without what this tool writes): which classes the
# base defines (class or module) and which methods have Ruby by hand.
def spinel_hand_written
  require_relative '../app_base/check'
  parts = AppBaseCheck.spinel_parts.reject { |p| p == SPINEL_WRAP_OUT }
  defs, errors = AppBaseCheck::RubyDefs.scan(parts)
  abort "boundary: Spinel sources: #{errors.join('; ')}" unless errors.empty?
  kinds = {}
  parts.each do |p|
    File.read(p).scan(/^\s*(class|module)\s+([A-Z]\w*)\b/) { |k, n| kinds[n] ||= k }
  end
  names = defs.to_h { |m| ["#{m.class_name}#{m.singleton ? '.' : '#'}#{m.name}", true] }
  [kinds, names, parts]
end

def spinel_norm(text) = text.gsub(/#.*$/, '').gsub(/[\s;]+/, ' ').strip

# { "class FmrbGfx" => [[method head, body lines], ...] } in sig/'s order.
def spinel_wrappers(table)
  kinds, hand, parts = spinel_hand_written
  sources = parts.map { |p| spinel_norm(File.read(p)) }
  out = Hash.new { |h, k| h[k] = [] }
  table.funcs.each do |f|
    next unless kinds.key?(f.klass) && !f.ruby_only

    body = spinel_wrap_body(f) or next
    head = "def #{f.singleton ? 'self.' : ''}#{f.method}#{f.params.empty? ? '' : "(#{f.params.map(&:name).join(', ')})"}"
    key = "#{f.klass}#{f.singleton ? '.' : '#'}#{f.method}"
    if hand[key]
      want = spinel_norm(([head] + body + ['end']).join("\n"))
      if sources.any? { |src| src.include?(want) }
        abort "boundary: #{key} is written by hand in a Spinel source as tools/boundary/gen.rb " \
              "writes it (#{SPINEL_WRAP_OUT.sub("#{ROOT}/", '')}); delete the hand-written copy"
      end
      next
    end
    out["#{kinds[f.klass]} #{f.klass}"] << [head, body, f.ruby_sig]
  end
  spx_records.each do |r|
    key = "#{r.klass}#{r.singleton ? '.' : '#'}#{r.name}"
    if hand[key]
      abort "boundary: #{key} is written by hand in a Spinel source; its record is " \
            'tools/boundary/spx_records.rb, which writes it (delete the hand-written copy)'
    end
    abort "boundary: spx_records.rb: no class #{r.klass} in the Spinel sources" unless kinds.key?(r.klass)
    out["#{kinds[r.klass]} #{r.klass}"] << [r.head, spx_record_body(r), "#{r.ctype} (tools/boundary/spx_records.rb)"]
  end
  spx_pass.each do |r|
    key = "#{r.klass}#{r.singleton ? '.' : '#'}#{r.name}"
    if hand[key]
      abort "boundary: #{key} is written by hand in a Spinel source; tools/boundary/spx_records.rb " \
            '(SPX_PASS) writes it (delete the hand-written copy)'
    end
    abort "boundary: spx_records.rb: no class #{r.klass} in the Spinel sources" unless kinds.key?(r.klass)
    out["#{kinds[r.klass]} #{r.klass}"] << [r.head, r.body, 'tools/boundary/spx_records.rb (SPX_PASS)']
  end
  out
end

# The Spinel kernel's record readers (tools/boundary/spx_records.rb's
# SPX_KERNEL_RECORDS, doc/archive/app_base_unify B7): { "class FmrbKernel" => [[head,
# body, note], ...] }. A reader the kernel base still writes by hand stops it.
SPINEL_KERNEL_BASE = File.join(ROOT, 'main/ruby/spinel/fmrb_kernel_base_spinel.rb')

def kernel_wrappers
  src = File.read(SPINEL_KERNEL_BASE)
  out = Hash.new { |h, k| h[k] = [] }
  spx_records(:kernel).each do |r|
    abort "boundary: spx_records.rb: #{r.spec[:method]}: the kernel's are FmrbKernel instance methods" \
      unless r.klass == 'FmrbKernel' && !r.singleton
    if src.match?(/^\s*def #{Regexp.escape(r.name)}\b/)
      abort "boundary: FmrbKernel##{r.name} is written by hand in #{SPINEL_KERNEL_BASE.sub("#{ROOT}/", '')}; " \
            'tools/boundary/spx_records.rb (SPX_KERNEL_RECORDS) writes it (delete the hand-written copy)'
    end
    out["class #{r.klass}"] << [r.head, spx_record_body(r), "#{r.ctype} (tools/boundary/spx_records.rb)"]
  end
  out
end

# ---------------------------------------------------------------- output

# What the other languages and the SDK see: the table without the Ruby-only
# functions (a record only they take stays; there is none today).
Table = Struct.new(:funcs, :hooks, :records, :hook_records)
def public_table(table)
  Table.new(table.funcs.reject(&:ruby_only), table.hooks, table.records, table.hook_records)
end

# From what a C app sees (its names, not the firmware's own), so renaming the
# firmware's side leaves it as it is.
def abi_hash(table)
  lines = table.funcs.map do |f|
    [f.api + (f.wide_ret? ? '->int64' : '') + (f.nilable? ? '?' : ''), f.c_args(api: true)].join(':')
  end
  lines += (table.records.values + table.hook_records.values).map do |r|
    ([r.api_cname] + r.fields.map { |x| "#{x.ty.ctype} #{x.name}" }).join(':')
  end
  lines += table.hooks.map { |h| "hook #{h.ret} #{h.method}:#{h.c_args}" }
  Digest::SHA256.hexdigest(lines.join("\n"))[0, 8]
end

# ja: false leaves out the Japanese half of each description (the SDK
# repository's copy of the C header, which keeps its sources ASCII).
# The Ruby templates get every function, the others the public ones; the ABI
# hash is the public table's in all of them (the firmware's and the SDK's agree).
def render(template, table, ja: true)
  pub = public_table(table)
  funcs = RUBY_TEMPLATES.include?(template) ? table.funcs : pub.funcs
  ERB.new(File.read(File.join(TEMPLATE_DIR, template)), trim_mode: '-')
     .result_with_hash(funcs: funcs, hooks: table.hooks, records: table.records.values,
                       hook_records: table.hook_records.values, abi_hash: abi_hash(pub), ja: ja,
                       wrappers: case template
                                 when 'fmrb_boundary_wrap.rb.erb' then spinel_wrappers(table)
                                 when 'fmrb_kernel_records.rb.erb' then kernel_wrappers
                                 end,
                       spx_records: template == 'fmrb_spx_records.h.erb' ? spx_records + spx_records(:kernel) : nil)
end

# ---------------------------------------------------------------- boundary.json

WASM_TYPE = { 'int64_t' => 'i64', 'uint64_t' => 'i64', 'double' => 'f64', 'float' => 'f32' }.freeze
def wasm_type(ctype) = ctype.end_with?('*') ? 'i32' : WASM_TYPE.fetch(ctype, 'i32')

# One C parameter: its name, C type (the names a C app sees), wasm type, and
# what it is: a value, a pointer (with the record or element it points at) or
# the length / count / buffer size that follows a pointer.
def manifest_param(ctype, name, params)
  h = { 'name' => name, 'c' => ctype, 'wasm' => wasm_type(ctype) }
  if ctype.end_with?('*')
    h['role'] = name == 'out' ? 'out' : 'pointer'
    base = ctype.sub(/\Aconst /, '').delete_suffix(' *').strip
    h['points_to'] = base
  elsif name == 'out_size'
    h['role'] = 'out_size'
  elsif name.end_with?('_len') && params.any? { |p| "#{p.name}_len" == name }
    h['role'] = 'length'
  elsif name.end_with?('_count') && params.any? { |p| "#{p.name}_count" == name }
    h['role'] = 'count'
  else
    h['role'] = 'value'
  end
  h
end

def manifest_ty(ty)
  h = { 'kind' => ty.kind.to_s }
  h['c'] = ty.ctype if ty.ctype
  h['choices'] = ty.values if ty.kind == :choice
  h['record'] = ty.record.api_cname if ty.kind == :record
  h['element'] = ty.elem.kind == :record ? ty.elem.record.api_cname : ty.elem.ctype if ty.kind == :array
  h['optional'] = true if ty.optional
  h
end

def manifest_record(r, hook_only)
  offset = 0
  { 'c_name' => r.api_cname, 'class' => r.klass, 'name' => r.name, 'size' => r.size,
    'hook_only' => hook_only,
    'fields' => r.fields.map do |f|
      h = { 'name' => f.name, 'c' => f.ty.ctype, 'kind' => f.ty.kind.to_s, 'offset' => offset }
      h['choices'] = f.ty.values if f.ty.kind == :choice
      offset += FIELD_SIZE.fetch(f.ty.ctype)
      h
    end }
end

def manifest(table)
  hook_size = table.hook_records.values.map(&:size).max
  {
    'about' => 'The Family mruby app boundary, generated by fmruby-core tools/boundary/gen.rb ' \
               'from sig/*.rbs -- do not edit. family-mruby-sdk generates its bindings from it.',
    'abi_hash' => abi_hash(table),
    'import_module' => 'fmrb',
    'results' => { 'failed' => -1, 'bad_argument' => -2, 'none' => -3 },
    'event_buffer' => hook_size ? { 'export' => 'fmrb_event_buffer', 'size' => (hook_size + 15) / 16 * 16 } : nil,
    'records' => table.records.values.map { |r| manifest_record(r, false) } +
                 table.hook_records.values.map { |r| manifest_record(r, true) },
    'functions' => table.funcs.map do |f|
      res = if f.returns_self? || f.ret == :void then { 'kind' => f.returns_self? ? 'status' : 'void' }
            else manifest_ty(f.ret)
            end
      res['c'] = f.ret_ctype
      res['wasm'] = wasm_type(f.ret_ctype)
      { 'import' => f.import_name, 'c_name' => f.api, 'class' => f.klass, 'method' => f.method,
        'ruby' => f.ruby_sig, 'doc' => f.doc_en, 'receiver' => f.recv,
        'args' => f.params.map { |p| { 'name' => p.name }.merge(manifest_ty(p.ty)) },
        'params' => f.c_params(api: true).map { |t, n| manifest_param(t, n, f.params) },
        'result' => res }
    end,
    'hooks' => table.hooks.map do |h|
      { 'export' => h.method, 'class' => h.klass, 'doc' => h.doc_en,
        'params' => h.params.flat_map { |p| C.params_of(p.ty, p.name, api: true) }
                    .map { |t, n| manifest_param(t, n, h.params) },
        'result' => h.ret == 'void' ? nil : { 'c' => h.ret, 'wasm' => wasm_type(h.ret) } }
    end
  }
end

def manifest_text(table) = "#{JSON.pretty_generate(manifest(public_table(table)), ascii_only: true)}\n"

def func_count(table)
  n = table.funcs.count(&:ruby_only)
  "#{table.funcs.size} functions#{n.zero? ? '' : " (#{n} Ruby only)"}"
end

# Only a changed file is rewritten, so a build that regenerates nothing new
# recompiles nothing.
def write_if_changed(path, text)
  return false if File.exist?(path) && File.read(path) == text

  FileUtils.mkdir_p(File.dirname(path))
  File.write(path, text)
  true
end

# Every qstr the generated MicroPython module names must be in the committed
# table; otherwise rake micropython:gen has to run again and its output be
# committed (report/w4a.md 1.5).
def check_qstrs(table)
  return [] unless File.exist?(MP_QSTR_TABLE)

  have = File.read(MP_QSTR_TABLE).scan(/^QDEF\d?\(MP_QSTR_(\w+),/).flatten.to_h { |q| [q, true] }
  text = render('fmrb_boundary_mp.inc.erb', table)
  text.scan(/MP_QSTR_(\w+)/).flatten.uniq.reject { |q| have[q] }
end

table = Collector.new.run
if (i = ARGV.index('--sdk'))
  dir = ARGV[i + 1] or abort 'usage: gen.rb --sdk <family-mruby-sdk directory>'
  abort "#{dir}: not a family-mruby-sdk checkout (no tinygo/)" unless File.directory?(File.join(dir, 'tinygo'))
  wrote = { File.join(dir, 'boundary/boundary.json') => manifest_text(table),
            File.join(dir, 'c/fmrb_boundary.h') => render('sdk_c.h.erb', table, ja: false) }
          .select { |path, text| write_if_changed(path, text) }.keys
  puts "boundary: SDK #{dir}: #{wrote.empty? ? 'nothing changed' : "wrote #{wrote.join(', ')}"} " \
       '(then run its tools/gen_bindings.rb)'
  exit
end
if ARGV.include?('--check')
  stale = SDK_OUTPUTS.reject { |t, path| File.exist?(path) && File.read(path) == render(t, table) }
  stale[:manifest] = MANIFEST unless File.exist?(MANIFEST) && File.read(MANIFEST) == manifest_text(table)
  unless stale.empty?
    abort "boundary SDK out of date with sig/: #{stale.values.map { |p| p.sub("#{ROOT}/", '') }.join(', ')}" \
          ' (run ruby tools/boundary/gen.rb and commit)'
  end
  missing = check_qstrs(table)
  unless missing.empty?
    abort "boundary: MicroPython's qstr table lacks #{missing.join(', ')} " \
          '(run rake micropython:gen and commit components/micropython/mp_embed)'
  end
  puts "boundary: SDK and MicroPython qstrs match sig/ (#{func_count(table)}, " \
       "#{table.records.size + table.hook_records.size} records, #{table.hooks.size} hooks)"
  exit
end

changed = OUTPUTS.merge(SDK_OUTPUTS).select { |t, path| write_if_changed(path, render(t, table)) }
changed[:manifest] = MANIFEST if write_if_changed(MANIFEST, manifest_text(table))
puts "boundary: #{func_count(table)}, #{table.records.size} records, " \
     "#{changed.empty? ? 'nothing changed' : "wrote #{changed.values.map { |p| p.sub("#{ROOT}/", '') }.join(', ')}"}"
