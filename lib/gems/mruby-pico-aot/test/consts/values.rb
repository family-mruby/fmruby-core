# What lookups.rb finds in another file
SIZE = 7                       # hidden by nearer ones in most classes
TOP = 11
RATIO = 0.75
module Kit
  SIZE = 100
  WIDE = 5_000_000_000
  TABLE = [3, 1, 4, 1, 5]
  MIXED = [1, 2.5, -3]
  BIG = [1, 5_000_000_000]
  SUM = [1, 2, 3].size * 2     # computed: it is the value that counts
  NAME = "kit"
  NONE = []
  NAMES = ["a", 1]
  LIMIT = 1.0 / 0.0
  class Part
    SIZE = 200
    DEEP = 12
  end
  module Inner
    SIZE = 300
  end
  def self.const_missing(name) = raise("const_missing #{name}")
end
module Mix
  MIXED_IN = 21
  TOP = 22
end
class Base
  include Mix
  BASE = 31
  SIZE = 32
end
