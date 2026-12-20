# A small Rack (the call(env) contract, Rack::Builder's use/run/map, a
# config.ru, Rack::Request and a few of rack's middlewares) for the Web apps
# (doc/rack_server), when the real rack is not on the board (N3: then the
# server of picoruby-fmrb-rack runs the real one). Pure Ruby. Initialized in
# a VM only when an app first names Rack, and not once the VM runs CRuby's
# libraries (lib/upstream/family_mruby.gembox, picoruby-fmrb-app's
# src/lazy_mrblib.c).
MRuby::Gem::Specification.new('picoruby-fmrb-rack-lite') do |spec|
  spec.license = 'MIT'
  spec.authors = ['Katsuhiko Kageyama']
  spec.summary = 'A small Rack for config.ru apps on Family mruby'
  # FmrbRack's helpers (array_body?, sha256_hex)
  spec.add_dependency 'picoruby-fmrb-rack'
end
