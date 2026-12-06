# The few core methods the app VM was missing that the editor's type list
# (sig/) has (doc/ai_app_dev D2c): Array#count, Hash#key, merge! and to_h,
# Integer#[], NilClass#to_i, to_f and to_h, Module#name, Kernel#proc and
# relinquish. In C, so a VM pays a method table entry and not a Ruby method
# body for each; the upstream gems that have them (mruby-hash-ext,
# mruby-object-ext, mruby-class-ext, mruby-proc-ext, mruby-enum-ext) would
# bring dozens more methods into every app's VM.
MRuby::Gem::Specification.new('picoruby-fmrb-core-ext') do |spec|
  spec.license = 'MIT'
  spec.author  = ['Katsuhiko Kageyama']
  spec.summary = 'Core methods listed in the editor type list (Family mruby)'
end
