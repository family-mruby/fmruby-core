MRuby::Gem::Specification.new('mruby-dir') do |spec|
  spec.license = 'MIT and MIT-like license'
  spec.authors = ['Internet Initiative Japan Inc.', 'Kevlin Henney']

  # family-mruby: upstream depends on mruby-io here (Dir.glob matches with
  # File.fnmatch and asks File what a name is). Family mruby's File and IO are
  # picoruby-fmrb-io / picoruby-fmrb-filesystem, which conflict with mruby-io,
  # so the dependency is dropped and Dir.glob stays unusable (it raises
  # NoMethodError for File.fnmatch). Owner decision of 2026-12-08
  # (doc/picoruby_sync/plan.md). Whole-file copy of mruby f601369b9.
end
