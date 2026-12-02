# An attr_reader in a subclass overrides the parent's def. Called on a
# receiver whose class is known, Spinel reads the field (test/
# attr_override_dispatch.rb, ChildA). Called on a polymorphic receiver, the
# dispatch switch picks the parent's def for the subclass and answers 0.
class Widget
  def value; 0; end
end

class Bar < Widget
  attr_reader :value
  def initialize; @value = 5; end
end

class Plain < Widget
end

class Field < Widget
  def initialize; @v = 7; end
  def value; @v; end
end

[Bar.new, Plain.new, Field.new].each { |w| puts w.value }
