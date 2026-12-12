# rakelib/app_base.rake
# The two app bases (the mruby gem and the Spinel base) against sig/
# (doc/archive/app_base_unify B1): every public method sig/ gives a class that both
# define must be in both, or be listed with its reason in
# tools/app_base/allow.yml. Host ruby with the rbs gem and Prism; part of
# `rake test`, so of `rake regress`.

namespace :app_base do
  desc "Check that the mruby and Spinel app bases both have every method sig/ declares"
  # boundary:gen first: the Spinel base's pass-on methods are generated
  # (main/ruby/spinel/fmrb_gen/fmrb_boundary_wrap.rb, doc/archive/app_base_unify B3).
  task :check => "boundary:gen" do
    sh "#{RbConfig.ruby} tools/app_base/check.rb"
  end
end
