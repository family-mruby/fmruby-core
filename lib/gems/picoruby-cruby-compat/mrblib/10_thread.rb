# Mutex and ConditionVariable for a VM with one thread: a lock is always
# free, and a wait returns at once (nobody else could signal it).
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
