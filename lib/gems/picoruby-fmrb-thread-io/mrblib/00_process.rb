# Process.clock_gettime, as CRuby has it, over the C half's clock
# (src/thread_io.c). The waits of this gem measure their limits with it;
# picoruby-cruby-compat, which depends on this gem, has it from here.
module Process
  CLOCK_REALTIME = 0 unless const_defined?(:CLOCK_REALTIME)
  CLOCK_MONOTONIC = 1 unless const_defined?(:CLOCK_MONOTONIC)
  CLOCK_PROCESS_CPUTIME_ID = 2 unless const_defined?(:CLOCK_PROCESS_CPUTIME_ID)

  unless respond_to?(:clock_gettime)
    def self.clock_gettime(id, unit = :float_second)
      t = __clock(id)
      case unit
      when :float_second then t
      when :float_millisecond then t * 1000.0
      when :float_microsecond then t * 1_000_000.0
      when :second then t.to_i
      when :millisecond then (t * 1000).to_i
      when :microsecond then (t * 1_000_000).to_i
      when :nanosecond then (t * 1_000_000_000).to_i
      else raise ArgumentError, "unexpected unit: #{unit}"
      end
    end
  end
end
