# What naming CRubyCompat costs a VM, and whether it sets up CRuby's
# threads (mruby-task-thread, mruby-task-monitor) with it (doc/rack_server
# N11a). Three steps, each after a full GC: a fresh VM, after the name
# CRubyCompat, after the name Thread (and a thread run and joined). One
# line in the log:
#   compat_threads: fresh=..KB compat=..KB (threads set up: false) thread=..KB ok
# "threads set up" asks the VM without setting them up: Thread is there from
# boot (mruby-kernel-ext), and has its class methods once the gem is set up.
class CompatThreadsProbeApp < FmrbApp
  def on_create
    @done = false
  end

  def threads_now?
    Thread.respond_to?(:__parkable?)
  end

  def used_kb
    GC.start
    FmrbApp.pool_used / 1024
  end

  def on_update
    return 1000 if @done
    @done = true
    fresh = used_kb
    CRubyCompat
    compat = used_kb
    early = threads_now?
    t = Thread.new { 6 * 7 }
    v = t.value
    thread = used_kb
    Log.info("compat_threads: fresh=#{fresh}KB compat=#{compat}KB (threads set up: #{early}) " \
             "thread=#{thread}KB #{v == 42 ? 'ok' : "bad #{v.inspect}"}")
    stop
    1000
  end
end
