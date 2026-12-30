# Kernel#sleep of the edge target (doc/cloudflare/instruction_s1.md): a long
# sleep lasts until a time of day, also when the machine is put away meanwhile.
# The table of who sleeps is the firmware's (edge/backend/long_sleep_edge.c).
# Also in a native program built with FMRB_NATIVE_LONG_SLEEP=1 and in a P4
# firmware built with FMRB_LONG_SLEEP=1, for apps that move between them and the
# edge target (instruction_s2.md).
MRuby::Gem::Specification.new('mruby-edge-long-sleep') do |spec|
  spec.license = 'MIT'
  spec.author  = ['Katsuhiko Kageyama']
  spec.summary = 'A sleep that goes on while the machine is put away (Family mruby, edge)'
  # Its sleep is the one that is wrapped.
  spec.add_dependency 'mruby-task', core: 'mruby-task'
end
