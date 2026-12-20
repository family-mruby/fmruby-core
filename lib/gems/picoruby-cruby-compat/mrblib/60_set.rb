# Set over a Hash, so it keeps the order things were added in, as CRuby's
# does (mruby-set's khash does not: chunky_png's palette, a sorted Set, came
# out in another order and the PNG with it).
unless Object.const_defined?(:Set)
  class Set
    include Enumerable

    def self.[](*items) = new(items)

    def initialize(enum = nil, &block)
      @hash = {}
      return if enum.nil?
      if block
        enum.each { |x| add(block.call(x)) }
      else
        merge(enum)
      end
    end

    def __hash = @hash
    protected :__hash

    def initialize_copy(other)
      super
      @hash = other.__hash.dup
    end

    def size = @hash.size
    alias length size
    def empty? = @hash.empty?
    def include?(o) = @hash.key?(o)
    alias member? include?
    alias === include?
    alias contain? include?

    def add(o)
      @hash[o] = true
      self
    end
    alias << add

    def add?(o)
      return nil if @hash.key?(o)
      add(o)
    end

    def delete(o)
      @hash.delete(o)
      self
    end

    def delete?(o)
      return nil unless @hash.key?(o)
      delete(o)
    end

    def clear
      @hash.clear
      self
    end

    def replace(enum)
      clear
      merge(enum)
    end

    def each(&block)
      return to_enum(:each) unless block
      @hash.each_key(&block)
      self
    end

    def to_a = @hash.keys
    def to_set = self
    def first(*n) = n.empty? ? @hash.keys.first : @hash.keys.first(n[0])

    def merge(*enums)
      enums.each { |e| e.each { |x| @hash[x] = true } }
      self
    end

    def subtract(enum)
      enum.each { |x| @hash.delete(x) }
      self
    end

    def |(enum) = dup.merge(enum)
    alias union |
    alias + |
    def -(enum) = dup.subtract(enum)
    alias difference -

    def &(enum)
      out = self.class.new
      enum.each { |x| out.add(x) if include?(x) }
      out
    end
    alias intersection &

    def ^(enum)
      n = self.class.new(enum)
      each { |x| n.add(x) unless n.delete?(x) }
      n
    end

    def subset?(other) = size <= other.size && all? { |x| other.include?(x) }
    alias <= subset?
    def superset?(other) = other.subset?(self)
    alias >= superset?
    def proper_subset?(other) = size < other.size && subset?(other)
    alias < proper_subset?
    def proper_superset?(other) = other.proper_subset?(self)
    alias > proper_superset?
    def intersect?(other) = other.any? { |x| include?(x) }
    def disjoint?(other) = !intersect?(other)

    def ==(other)
      return true if equal?(other)
      other.is_a?(Set) && size == other.size && other.all? { |x| include?(x) }
    end

    def eql?(other) = self == other
    def hash = @hash.keys.map(&:hash).sort.hash

    def map!
      replace(map { |x| yield x })
    end
    alias collect! map!

    def select!
      n = size
      @hash.keys.each { |x| @hash.delete(x) unless yield(x) }
      n == size ? nil : self
    end
    alias filter! select!

    def reject!
      n = size
      @hash.keys.each { |x| @hash.delete(x) if yield(x) }
      n == size ? nil : self
    end

    def keep_if(&b) = (select!(&b); self)
    def delete_if(&b) = (reject!(&b); self)

    def classify
      out = {}
      each { |x| (out[yield(x)] ||= self.class.new) << x }
      out
    end

    def freeze
      @hash.freeze
      super
    end

    def inspect = "#<Set: {#{to_a.map(&:inspect).join(', ')}}>"
    alias to_s inspect
  end

  module Enumerable
    def to_set(klass = Set, &block) = klass.new(self, &block)
  end

  class Array
    def to_set(klass = Set, &block) = klass.new(self, &block)
  end
end
