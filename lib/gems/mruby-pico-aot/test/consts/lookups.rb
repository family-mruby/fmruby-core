# Constants of other files and classes, each found the way Ruby does. The
# methods n_ are refused, for the reason in the line above them.
class Plain
  OWN = 5
  FROM = OWN * Kit::SIZE + TOP
  LIST = [TOP, Kit::Part::DEEP, OWN]
  # @native
  #: () -> int32
  def top = TOP
  # @native
  #: () -> int32
  def object = SIZE
  # @native
  #: () -> float32
  def ratio = RATIO
  # @native
  #: () -> int64
  def wide = Kit::WIDE
  # @native
  #: () -> int32
  def path = Kit::SIZE * 1000 + Kit::Part::SIZE + Kit::Inner::SIZE
  # @native
  #: () -> int32
  def rooted = ::SIZE + ::Kit::SUM
  # @native
  #: (int32) -> int32
  def table(i) = Kit::TABLE[i] + Kit::TABLE.size * 10 + Kit::TABLE[0]
  # @native
  #: (int32) -> float32
  def mixed(i) = Kit::MIXED[i] + 0.0
  # @native
  #: (int32) -> int64
  def big(i) = Kit::BIG[i % 2]
  # @native
  #: () -> int32
  def from = FROM + LIST[0] * 1000 + LIST[1]

  # Kit::NOWHERE is not a constant of this class, and not defined elsewhere yet
  # @native
  #: () -> int32
  def n_none = Kit::NOWHERE
  # NOWHERE is not a constant of this class, and not defined elsewhere yet
  # @native
  #: () -> int32
  def n_bare = NOWHERE
  # Kit::NAME is neither a number nor an array of numbers
  # @native
  #: () -> int32
  def n_text = Kit::NAME
  # Kit is neither a number nor an array of numbers
  # @native
  #: () -> int32
  def n_module = Kit
  # TOP::SIZE is neither a number nor an array of numbers
  # @native
  #: () -> int32
  def n_through = TOP::SIZE
  # Kit::NONE is an empty array
  # @native
  #: () -> int32
  def n_empty = Kit::NONE[0]
  # Kit::NAMES
  # @native
  #: () -> int32
  def n_names = Kit::NAMES[1]
  # Kit::LIMIT is n
  # @native
  #: () -> float32
  def n_limit = Kit::LIMIT
  # Kit::Part::TOP is not a constant of this class, and not defined elsewhere yet
  # @native
  #: () -> int32
  def n_part = Kit::Part::TOP
  # only names can be in front of ::
  # @native
  #: () -> int32
  def n_self = self.class::OWN
end

module Kit
  class Part
    # @native
    #: () -> int32
    def own = SIZE + TABLE[2]
    # @native
    #: () -> int32
    def outer = SUM + TOP
  end

  class Other
    # @native
    #: () -> int32
    def outer = SIZE
    # @native
    #: () -> int32
    def beside = Part::SIZE + Inner::SIZE
  end
end

class Kit::Apart                # Kit is no scope of it
  # @native
  #: () -> int32
  def object = SIZE
end

class Child < Base
  # @native
  #: () -> int32
  def parent = SIZE + BASE
  # @native
  #: () -> int32
  def mixed_in = TOP + MIXED_IN
  # @native
  #: () -> int32
  def path = Child::MIXED_IN + Child::SIZE
end

module Kit
  class Heir < Base             # the scope around it comes before its parent
    # @native
    #: () -> int32
    def object = SIZE + TOP
  end
end
