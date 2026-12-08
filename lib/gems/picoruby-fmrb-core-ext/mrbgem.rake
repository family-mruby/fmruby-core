# The few core methods the app VM was missing that the editor's type list
# (sig/) has (doc/ai_app_dev D2c): Integer#[], Module#name, Kernel#proc and
# relinquish. In C, so a VM pays a method table entry and not a Ruby method
# body for each; the upstream gems that have them (mruby-class-ext,
# mruby-proc-ext) would bring dozens more methods into every app's VM.
# Array#count, Hash#key, merge!, to_h and NilClass#to_i, to_f, to_h were here
# until mruby-enum-ext, -hash-ext and -object-ext came in
# (doc/picoruby_sync/report/y5b.md).
MRuby::Gem::Specification.new('picoruby-fmrb-core-ext') do |spec|
  spec.license = 'MIT'
  spec.author  = ['Katsuhiko Kageyama']
  spec.summary = 'Core methods listed in the editor type list (Family mruby)'
end
