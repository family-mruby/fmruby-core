MRuby::Gem::Specification.new('picoruby-fmrb-const') do |spec|
  spec.license = 'MIT'
  spec.author  = ['Katsuhiko Kageyama']
  spec.summary = 'Family mruby shared constants module'

  spec.add_dependency 'picoruby-machine'
  # mrblib answers require's __require_more_paths (the board's Ruby gems)
  spec.add_dependency 'picoruby-require'
end
