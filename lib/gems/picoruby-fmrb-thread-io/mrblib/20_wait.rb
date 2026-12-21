# A turn of a wait (IO.select, a socket's read): where the VM has CRuby's
# threads over mruby-task (mruby-task-thread) and the caller runs on a task
# that can be parked, the task sleeps and the other threads run meanwhile;
# elsewhere the whole VM waits (Machine.delay_ms), as before.
module FmrbThreadIO
  WAIT_TURN_MS = 10

  # whether a wait here can let the other threads run: on a task, not under
  # a C function, and some thread besides the main one was made
  def self.threads_wait?
    return false unless Object.const_defined?(:Thread) && Thread.respond_to?(:__parkable?)
    return false unless Thread.respond_to?(:__by_task) && Thread.__by_task.size > 1

    Thread.__on_task? && Thread.__parkable?
  end

  def self.wait_turn(ms = WAIT_TURN_MS)
    if threads_wait?
      sleep_ms(ms)
    elsif Object.const_defined?(:Machine) && Machine.respond_to?(:delay_ms)
      Machine.delay_ms(ms)
    end
  end

  # Whether the VM has the constant now, without setting up a lazy gem of
  # that name (picoruby-fmrb-app's src/lazy_mrblib.c keeps mruby's own
  # const_defined? as __const_defined_at_boot?): a VM that names Thread
  # does not get the socket gem for it.
  def self.__has?(name)
    if Object.respond_to?(:__const_defined_at_boot?)
      Object.__const_defined_at_boot?(name)
    else
      Object.const_defined?(name)
    end
  end
end

# IO.select(readers, writers, errors, timeout): a reader is ready when it
# has data or has ended (a socket, 30_socket.rb), says ready? or cannot say
# (a file always is); writers are always ready. While none is, it waits a
# turn (FmrbThreadIO.wait_turn: the other threads run, if there are any) up
# to timeout (seconds; nil waits on).
if Object.const_defined?(:Machine) && Machine.respond_to?(:delay_ms) && !IO.respond_to?(:select)
  class IO
    def self.select(readers, writers = nil, _errors = nil, timeout = nil)
      limit = timeout ? Process.clock_gettime(Process::CLOCK_MONOTONIC) + timeout : nil
      w = writers || []
      while true
        r = (readers || []).select do |io|
          if io.respond_to?(:__tio_readable?)
            io.__tio_readable?
          else
            !io.respond_to?(:ready?) || io.ready?
          end
        end
        return [r, w, []] unless r.empty? && w.empty?
        return nil if limit && Process.clock_gettime(Process::CLOCK_MONOTONIC) >= limit

        FmrbThreadIO.wait_turn
      end
    end
  end
end
