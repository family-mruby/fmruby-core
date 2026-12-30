# A sleep of LEAST seconds or more ends at a time of day. The machine's own
# clock does not count the time it was put away, so the Task looks at the time
# of day every TURN_MS, and what it is waiting for is in a table where the host
# finds when to bring the machine back. A shorter sleep is mruby-task's.
module FmrbLongSleep
  LEAST = 10
  TURN_MS = 100

  def self.wait(sec)
    from = now
    till = from + sec * 1000.0
    begin
      while (left = till - now) > 0
        # Every time: after a move to another machine it is another table.
        begin_until(till)
        sleep_ms(left < TURN_MS ? left.to_i + 1 : TURN_MS)
      end
    ensure
      end_now
    end
    # As in CRuby: how long it really was.
    ((now - from) / 1000).round
  end
end

module Kernel
  # Kernel itself has it by its own name too, from here.
  alias __machine_sleep sleep

  def sleep(sec = (forever = true; nil))
    return __machine_sleep if forever
    return FmrbLongSleep.wait(sec) if sec.is_a?(Numeric) && sec >= FmrbLongSleep::LEAST
    __machine_sleep(sec)
  end

  def self.sleep(sec = (forever = true; nil))
    return __machine_sleep if forever
    return FmrbLongSleep.wait(sec) if sec.is_a?(Numeric) && sec >= FmrbLongSleep::LEAST
    __machine_sleep(sec)
  end
end
