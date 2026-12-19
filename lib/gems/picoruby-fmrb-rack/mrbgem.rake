# A small Rack (the call(env) contract, Rack::Builder's use/run/map, a
# config.ru, Rack::Request and a few of rack's middlewares) and the HTTP
# server and app that serve a config.ru from a folder with an .app.toml
# carrying `rack = "config.ru"` (doc/rack_server). Pure Ruby: not the real
# rack, which does not fit the VM's pool yet. Initialized in a VM only when
# an app first names Rack or FmrbRack (lib/upstream/family_mruby.gembox,
# picoruby-fmrb-app's src/lazy_mrblib.c).
MRuby::Gem::Specification.new('picoruby-fmrb-rack') do |spec|
  spec.license = 'MIT'
  spec.authors = ['Katsuhiko Kageyama']
  spec.summary = 'A small Rack and an HTTP server for config.ru apps on Family mruby'
  spec.add_dependency 'picoruby-fmrb-app'
  spec.add_dependency 'picoruby-socket'
end
