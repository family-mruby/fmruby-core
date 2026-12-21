# What a Family mruby app needs to run threads beside its drawing and to
# read a socket from one of them (doc/rack_server N10, N14): CRuby's names
# of the threads (Thread.current, Mutex, Queue, SizedQueue, Monitor) in
# their one-thread forms where the build has no mruby-task-thread, and the
# waits (IO.select, a socket's reads) that let the threads of
# mruby-task-thread run. Without CRuby's libraries: picoruby-cruby-compat
# depends on this gem, but an app that names only Thread or Queue gets this
# gem alone (lib/upstream/family_mruby.gembox, picoruby-fmrb-app's
# src/lazy_mrblib.c).
MRuby::Gem::Specification.new('picoruby-fmrb-thread-io') do |spec|
  spec.license = 'MIT'
  spec.author  = 'Family mruby'
  spec.summary = 'Threads beside the drawing and socket waits that let them run, for Family mruby apps'
  spec.description = 'A one-thread Mutex and ConditionVariable, Thread.current and its variables, Queue and SizedQueue, ' \
                     'Monitor and MonitorMixin (each only where the build has no mruby-task-thread or ' \
                     'mruby-task-monitor), Process.clock_gettime, IO.select that sees an ended connection, ' \
                     "TCPSocket.new with CRuby 3's arguments, a socket's getbyte, read and gets, and socket reads " \
                     'and IO.select that let the threads of mruby-task-thread run while they wait. ' \
                     'Each is defined only where the VM does not have it already.'

  spec.add_conflict 'picoruby-mrubyc'

  # require "thread" and the others: the features are built in
  spec.require_features = %w[thread monitor io/nonblock io/wait]
end
