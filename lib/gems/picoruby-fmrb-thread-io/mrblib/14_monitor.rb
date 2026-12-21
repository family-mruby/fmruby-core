# require "monitor": Monitor and MonitorMixin (CRuby's are in C) for a VM
# with one thread. A monitor counts how deep it was entered; a condition's
# wait returns at once (no other thread could signal it).
# Not where the VM has CRuby threads as lazy gems (see 10_thread.rb).
unless Object.respond_to?(:__lazy_threads?) && Object.__lazy_threads?
  unless Object.const_defined?(:Monitor)
    class Monitor
      def initialize
        @mon_count = 0
      end

      def enter
        @mon_count += 1
        nil
      end
      alias mon_enter enter

      def exit
        raise ThreadError, "current thread not owner" if @mon_count <= 0

        @mon_count -= 1
        nil
      end
      alias mon_exit exit

      def try_enter
        enter
        true
      end
      alias try_mon_enter try_enter
      alias mon_try_enter try_enter

      def synchronize
        enter
        begin
          yield
        ensure
          self.exit
        end
      end
      alias mon_synchronize synchronize

      def mon_locked? = @mon_count > 0
      def mon_owned? = @mon_count > 0

      def mon_check_owner
        raise ThreadError, "current thread not owner" unless mon_owned?
      end

      def new_cond = MonitorMixin::ConditionVariable.new(self)
      def wait_for_cond(_cond, _timeout) = true
    end

    module MonitorMixin
      class ConditionVariable
        def initialize(monitor)
          @monitor = monitor
        end

        def wait(_timeout = nil)
          @monitor.mon_check_owner
          true
        end

        def wait_while
          yield
          nil
        end

        def wait_until
          yield
          nil
        end

        def signal = nil
        def broadcast = nil
      end

      def self.extend_object(obj)
        super
        obj.__send__(:mon_initialize)
      end

      def mon_try_enter = @mon_data.try_enter
      alias try_mon_enter mon_try_enter
      def mon_enter = @mon_data.enter
      def mon_exit = @mon_data.exit
      def mon_locked? = @mon_data.mon_locked?
      def mon_owned? = @mon_data.mon_owned?

      def mon_synchronize(&block)
        @mon_data.synchronize(&block)
      end
      alias synchronize mon_synchronize

      def new_cond = ::MonitorMixin::ConditionVariable.new(@mon_data)

      private

      def initialize(...)
        super
        mon_initialize
      end

      def mon_initialize
        @mon_data = ::Monitor.new
      end

      def mon_check_owner = @mon_data.mon_check_owner
    end
  end
end
