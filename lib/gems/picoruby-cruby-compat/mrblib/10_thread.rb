# Mutex and ConditionVariable for a VM with one thread: a lock is always
# free, and a wait returns at once (nobody else could signal it).
# Where the VM has CRuby threads as lazy gems (mruby-task-thread and
# mruby-task-monitor: the devices, the simulation, the native program),
# they are set up when an app first names Thread, Mutex, Queue or Monitor,
# and these one-thread forms would hide them. Asked without setting them up.
unless Object.respond_to?(:__lazy_threads?) && Object.__lazy_threads?
  unless Object.const_defined?(:Mutex)
    class Mutex
      def initialize
        @locked = false
      end

      def synchronize
        @locked = true
        yield
      ensure
        @locked = false
      end

      def lock
        @locked = true
        self
      end

      def unlock
        @locked = false
        self
      end

      def try_lock
        return false if @locked
        @locked = true
      end

      def locked? = @locked
      def owned? = @locked
    end
  end

  unless Object.const_defined?(:ConditionVariable)
    class ConditionVariable
      def wait(_mutex = nil, _timeout = nil) = self
      def signal = self
      def broadcast = self
    end
  end
end
