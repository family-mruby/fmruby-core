MRuby::Gem::Specification.new('mruby-pico-aot') do |spec|
  spec.license = 'MIT'
  spec.authors = ['Katsuhiko Kageyama']
  spec.summary = 'Numeric Ruby methods as machine code: the part that calls them'
  # Only the binding (src/). The VM must have MRB_NO_BOXING and MRB_INT64. A
  # program calls one of the functions of include/paot_bind.h.
end
