# frozen_string_literal: true

# A very small GraphQL reader for the local mesh server.
#
# It reads one operation (query / mutation / subscription), its variables and
# its selection sets, and shapes a resolver's plain Ruby value (Hashes and
# Arrays) by the selection set. That is all the mesh needs: no fragments
# beyond inline ones, no validation against the schema, no introspection.
# Apollo adds __typename to every selection set, so the shaper fills it in
# from a small table of field types.
module MiniGraphQL
  class ParseError < StandardError; end

  Field = Struct.new(:alias_name, :name, :args, :selections) do
    def key = alias_name || name
  end
  Operation = Struct.new(:type, :name, :selections)
  Var = Struct.new(:name)

  class Lexer
    PUNCT = %w[{ } ( ) [ ] : ! $ = @ |].freeze

    def initialize(src)
      @src = src
      @pos = 0
      @tokens = []
      tokenize
    end

    attr_reader :tokens

    private

    def tokenize
      while @pos < @src.size
        c = @src[@pos]
        if c =~ /[\s,]/ || c == "\uFEFF"
          @pos += 1
        elsif c == "#"
          @pos += 1 while @pos < @src.size && @src[@pos] != "\n"
        elsif @src[@pos, 3] == "..."
          @tokens << [:punct, "..."]
          @pos += 3
        elsif PUNCT.include?(c)
          @tokens << [:punct, c]
          @pos += 1
        elsif c =~ /[A-Za-z_]/
          start = @pos
          @pos += 1 while @pos < @src.size && @src[@pos] =~ /[A-Za-z0-9_]/
          @tokens << [:name, @src[start...@pos]]
        elsif c =~ /[-0-9]/
          start = @pos
          @pos += 1
          @pos += 1 while @pos < @src.size && @src[@pos] =~ /[0-9.eE+-]/
          text = @src[start...@pos]
          @tokens << [:number, text.include?(".") || text =~ /[eE]/ ? text.to_f : text.to_i]
        elsif c == '"'
          @tokens << [:string, read_string]
        else
          raise ParseError, "unexpected character #{c.inspect} at #{@pos}"
        end
      end
      @tokens << [:eof, nil]
    end

    def read_string
      if @src[@pos, 3] == '"""'
        stop = @src.index('"""', @pos + 3) or raise ParseError, "unterminated block string"
        text = @src[(@pos + 3)...stop]
        @pos = stop + 3
        return text
      end
      @pos += 1
      out = +""
      while @pos < @src.size
        c = @src[@pos]
        if c == '"'
          @pos += 1
          return out
        elsif c == "\\"
          n = @src[@pos + 1]
          case n
          when "n" then out << "\n"
          when "t" then out << "\t"
          when "r" then out << "\r"
          when "b" then out << "\b"
          when "f" then out << "\f"
          when "u"
            out << @src[@pos + 2, 4].to_i(16).chr(Encoding::UTF_8)
            @pos += 4
          else out << n
          end
          @pos += 2
        else
          out << c
          @pos += 1
        end
      end
      raise ParseError, "unterminated string"
    end
  end

  class Parser
    def self.parse(src) = new(src).parse_document

    def initialize(src)
      @tokens = Lexer.new(src).tokens
      @i = 0
    end

    def parse_document
      ops = []
      until peek_type == :eof
        if peek == [:name, "fragment"]
          raise ParseError, "named fragments are not supported"
        end
        ops << parse_operation
      end
      raise ParseError, "no operation" if ops.empty?
      ops.first
    end

    private

    def peek = @tokens[@i]
    def peek_type = @tokens[@i][0]
    def peek_punct?(p) = peek == [:punct, p]

    def advance
      t = @tokens[@i]
      @i += 1
      t
    end

    def expect_punct(p)
      t = advance
      raise ParseError, "expected #{p}, got #{t[1].inspect}" unless t == [:punct, p]
    end

    def expect_name
      t = advance
      raise ParseError, "expected a name, got #{t[1].inspect}" unless t[0] == :name
      t[1]
    end

    def parse_operation
      if peek_punct?("{")
        return Operation.new("query", nil, parse_selection_set)
      end
      type = expect_name
      raise ParseError, "unknown operation #{type}" unless %w[query mutation subscription].include?(type)
      name = peek_type == :name ? expect_name : nil
      skip_variable_definitions if peek_punct?("(")
      skip_directives
      Operation.new(type, name, parse_selection_set)
    end

    # Variable types and defaults are not checked; the values come from the
    # request's "variables" object.
    def skip_variable_definitions
      depth = 0
      loop do
        t = advance
        depth += 1 if t == [:punct, "("]
        depth -= 1 if t == [:punct, ")"]
        break if depth.zero?
        raise ParseError, "unterminated variable definitions" if t[0] == :eof
      end
    end

    def skip_directives
      while peek_punct?("@")
        advance
        expect_name
        parse_arguments if peek_punct?("(")
      end
    end

    def parse_selection_set
      expect_punct("{")
      fields = []
      until peek_punct?("}")
        if peek_punct?("...")
          advance
          # Inline fragment: "... on Type { ... }" or "... { ... }".
          if peek == [:name, "on"]
            advance
            expect_name
          end
          skip_directives
          fields.concat(parse_selection_set)
        else
          fields << parse_field
        end
      end
      expect_punct("}")
      fields
    end

    def parse_field
      name = expect_name
      alias_name = nil
      if peek_punct?(":")
        advance
        alias_name = name
        name = expect_name
      end
      args = peek_punct?("(") ? parse_arguments : {}
      skip_directives
      selections = peek_punct?("{") ? parse_selection_set : nil
      Field.new(alias_name, name, args, selections)
    end

    def parse_arguments
      expect_punct("(")
      args = {}
      until peek_punct?(")")
        key = expect_name
        expect_punct(":")
        args[key] = parse_value
      end
      expect_punct(")")
      args
    end

    def parse_value
      t = advance
      case t[0]
      when :number, :string then t[1]
      when :name
        case t[1]
        when "true" then true
        when "false" then false
        when "null" then nil
        else t[1] # enum value
        end
      when :punct
        case t[1]
        when "$" then Var.new(expect_name)
        when "["
          list = []
          list << parse_value until peek_punct?("]")
          advance
          list
        when "{"
          obj = {}
          until peek_punct?("}")
            k = expect_name
            expect_punct(":")
            obj[k] = parse_value
          end
          advance
          obj
        else raise ParseError, "unexpected #{t[1]}"
        end
      else
        raise ParseError, "unexpected end"
      end
    end
  end

  # Replace variable references by the request's values.
  def self.resolve_args(args, variables)
    args.transform_values { |v| resolve_value(v, variables) }
  end

  def self.resolve_value(v, variables)
    case v
    when Var then variables[v.name]
    when Array then v.map { |x| resolve_value(x, variables) }
    when Hash then v.transform_values { |x| resolve_value(x, variables) }
    else v
    end
  end

  # Shape +value+ by +selections+. +type+ is the GraphQL type name of value
  # and +types+ maps "Type" => { "field" => "FieldType" } for object fields.
  def self.shape(value, selections, type, types)
    return value if selections.nil? || value.nil?
    return value.map { |v| shape(v, selections, type, types) } if value.is_a?(Array)

    out = {}
    selections.each do |f|
      if f.name == "__typename"
        out[f.key] = type
        next
      end
      raw = value.key?(f.name) ? value[f.name] : value[f.name.to_sym]
      child_type = types.dig(type, f.name)
      out[f.key] = shape(raw, f.selections, child_type, types)
    end
    out
  end
end
