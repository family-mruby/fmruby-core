# StringScanner over byte positions (strscan), on the VM's Regexp
class StringScanner
  attr_reader :string, :matched

  def initialize(string, _fixed_anchor = false)
    @string = string
    @pos = 0
    @matched = nil
    @last = nil
    @anchored = {}
  end

  def pos = @pos
  alias pointer pos

  def pos=(n)
    n += @string.bytesize if n < 0
    raise RangeError, "index out of range" if n < 0 || n > @string.bytesize
    @pos = n
  end
  alias pointer= pos=

  def string=(s)
    @string = s
    reset
    s
  end

  # more of the string to scan, the position kept
  def concat(str)
    @string << str
    self
  end
  alias << concat

  def reset
    @pos = 0
    @matched = nil
    @last = nil
    self
  end

  def terminate
    @pos = @string.bytesize
    @matched = nil
    self
  end

  def eos? = @pos >= @string.bytesize
  def beginning_of_line? = @pos == 0 || @string.getbyte(@pos - 1) == 10
  def rest = @string.byteslice(@pos, @string.bytesize - @pos) || ""
  def rest_size = @string.bytesize - @pos
  def peek(n) = @string.byteslice(@pos, n) || ""
  def matched? = !@matched.nil?
  def matched_size = @matched&.bytesize
  def pre_match = @last && @string.byteslice(0, @last_pos)
  def post_match = @last && @string.byteslice(@pos, @string.bytesize - @pos)

  def [](i)
    @last && @last[i]
  end

  def captures = @last&.captures

  def scan(pattern) = __do(pattern, true, true)
  def match?(pattern) = (s = __do(pattern, false, true)) && s.bytesize
  def check(pattern) = __do(pattern, false, true)
  def skip(pattern) = (s = __do(pattern, true, true)) && s.bytesize
  def scan_until(pattern) = __do(pattern, true, false)
  def skip_until(pattern) = (s = __do(pattern, true, false)) && s.bytesize
  def check_until(pattern) = __do(pattern, false, false)
  def exist?(pattern) = (s = __do(pattern, false, false)) && s.bytesize

  def getch
    return nil if eos?
    c = rest[0]
    @last_pos = @pos
    @pos += c.bytesize
    @last = nil
    @matched = c
  end

  def get_byte
    return nil if eos?
    @last_pos = @pos
    @matched = @string.byteslice(@pos, 1)
    @pos += 1
    @last = nil
    @matched
  end

  def unscan
    raise StandardError, "unscan error: nothing to unscan" unless @matched
    @pos = @last_pos
    @matched = nil
    @last = nil
    self
  end

  def inspect = "#<StringScanner #{@pos}/#{@string.bytesize}>"

  private

  # advance: move the position; anchored: the match must start here.
  # Returns what was matched (from the position to the end of the match).
  def __do(pattern, advance, anchored)
    r = rest
    if pattern.is_a?(String)
      if anchored
        return __miss unless r.start_with?(pattern)
        len = pattern.bytesize
      else
        i = r.byteindex(pattern)
        return __miss unless i
        len = i + pattern.bytesize
      end
      @last = nil
    else
      re = anchored ? (@anchored[pattern] ||= Regexp.new("\\A(?:#{pattern.source})", pattern.options)) : pattern
      m = re.match(r)
      return __miss unless m
      # MatchData#end counts characters
      len = m.respond_to?(:byteend) ? m.byteend(0) : r[0, m.end(0)].bytesize
      @last = m
    end
    s = r.byteslice(0, len)
    @last_pos = @pos
    @pos += len if advance
    @matched = anchored ? s : (@last ? @last[0] : pattern)
    s
  end

  def __miss
    @matched = nil
    @last = nil
    nil
  end
end
