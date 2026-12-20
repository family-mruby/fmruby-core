# What CRuby's Thread has that a library asks of it, for a VM with one
# thread: Thread.current (the same object for the whole VM) with its
# fiber-local and thread variables, Thread::Mutex and the other names under
# Thread, and Queue and SizedQueue. A pop on an empty queue cannot wait for
# another thread here, so it raises ThreadError as CRuby's pop(true) does.
# Not where the VM has CRuby threads as lazy gems (see 10_thread.rb).
unless Object.respond_to?(:__lazy_threads?) && Object.__lazy_threads?
  class ThreadError < StandardError; end unless Object.const_defined?(:ThreadError)

  class Thread
    unless respond_to?(:current)
      def self.current = (@__compat_main ||= allocate)
      def self.main = current
      def self.list = [current]

      def [](key) = __compat_locals[key.to_sym]

      def []=(key, value)
        __compat_locals[key.to_sym] = value
      end

      def key?(key) = __compat_locals.key?(key.to_sym)
      def keys = __compat_locals.keys
      def thread_variable_get(key) = __compat_vars[key.to_sym]

      def thread_variable_set(key, value)
        __compat_vars[key.to_sym] = value
      end

      def thread_variable?(key) = __compat_vars.key?(key.to_sym)
      def thread_variables = __compat_vars.keys
      def alive? = true
      def status = "run"
      def name = "main"

      private

      def __compat_locals = (@__compat_locals ||= {})
      def __compat_vars = (@__compat_vars ||= {})
    end
  end

  unless Object.const_defined?(:Queue)
    class ClosedQueueError < StopIteration; end unless Object.const_defined?(:ClosedQueueError)

    class Queue
      def initialize(items = nil)
        @que = items ? items.to_a.dup : []
        @closed = false
      end

      def push(obj)
        raise ClosedQueueError, "queue closed" if @closed

        @que.push(obj)
        self
      end
      alias << push
      alias enq push

      # pop(non_block = false, timeout: nil): nothing else could push while
      # this waits, so an empty queue raises (or answers nil when closed or
      # given a timeout, as CRuby does then)
      def pop(non_block = false, timeout: nil)
        return @que.shift unless @que.empty?
        return nil if @closed || (!non_block && timeout)

        raise ThreadError, "queue empty"
      end
      alias shift pop
      alias deq pop

      def close
        @closed = true
        self
      end

      def closed? = @closed
      def empty? = @que.empty?
      def size = @que.size
      alias length size
      def clear = (@que.clear; self)
      def num_waiting = 0
      def freeze = raise(TypeError, "cannot freeze #{self}")
    end

    class SizedQueue < Queue
      attr_reader :max

      def initialize(max)
        raise ArgumentError, "queue size must be positive" unless max.to_i > 0

        super()
        @max = max.to_i
      end

      def max=(n)
        raise ArgumentError, "queue size must be positive" unless n.to_i > 0

        @max = n.to_i
      end

      # a full queue cannot wait for a pop here: raises as push(obj, true) does
      def push(obj, non_block = false, timeout: nil)
        if size >= @max
          return nil if timeout

          raise ThreadError, "queue full"
        end
        super(obj)
      end
      alias << push
      alias enq push
    end
  end

  class Thread
    Mutex = ::Mutex unless const_defined?(:Mutex, false)
    ConditionVariable = ::ConditionVariable unless const_defined?(:ConditionVariable, false)
    Queue = ::Queue unless const_defined?(:Queue, false)
    SizedQueue = ::SizedQueue unless const_defined?(:SizedQueue, false)
  end
end
