# The HTTP server and app that serve a config.ru from a folder with an
# .app.toml carrying `rack = "config.ru"` (doc/rack_server), on the real rack
# when the board has it, on the SD card or in storage (N3,
# tools/fmrb_sd_gems.rb), and on the small one of picoruby-fmrb-rack-lite
# otherwise. Pure Ruby. Initialized in a VM only
# when an app first names FmrbRack (lib/upstream/family_mruby.gembox,
# picoruby-fmrb-app's src/lazy_mrblib.c).
MRuby::Gem::Specification.new('picoruby-fmrb-rack') do |spec|
  spec.license = 'MIT'
  spec.authors = ['Katsuhiko Kageyama']
  spec.summary = 'An HTTP server for config.ru apps on Family mruby'
  spec.add_dependency 'picoruby-fmrb-app'
  # The browser build has no sockets: its server is the page's
  # (src/page_server.c, the Service Worker's requests)
  spec.add_dependency 'picoruby-socket' unless build.cc.defines.include?('FMRB_PLATFORM_WASM=1')
end
