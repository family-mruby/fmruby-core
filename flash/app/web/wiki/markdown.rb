# A small Markdown to HTML converter for the wiki: headings (#), paragraphs,
# lists (- and 1.), quotes (>), fenced code (```), `code`, **strong**,
# *em*, [text](url) and the wiki's own [[Page name]] links. Enough for
# notes; not CommonMark. The text is escaped first, so HTML in a page shows
# as text.
require "rack/utils"

module MiniMarkdown
  # link: a block given a page name, returning its URL
  def self.to_html(text, &link)
    out = []
    lines = text.gsub("\r\n", "\n").split("\n")
    i = 0
    while i < lines.size
      line = lines[i]
      if line.start_with?("```")
        code = []
        i += 1
        while i < lines.size && !lines[i].start_with?("```")
          code << lines[i]
          i += 1
        end
        i += 1
        out << "<pre><code>#{esc(code.join("\n"))}</code></pre>"
      elsif (m = line.match(/\A(\#{1,6})\s+(.*)\z/))
        n = m[1].size
        out << "<h#{n}>#{inline(m[2], &link)}</h#{n}>"
        i += 1
      elsif line.match?(/\A\s*([-*]|\d+\.)\s+/)
        tag = line.match?(/\A\s*\d+\./) ? "ol" : "ul"
        items = []
        while i < lines.size && (m = lines[i].match(/\A\s*(?:[-*]|\d+\.)\s+(.*)\z/))
          items << "<li>#{inline(m[1], &link)}</li>"
          i += 1
        end
        out << "<#{tag}>#{items.join}</#{tag}>"
      elsif line.start_with?(">")
        quote = []
        while i < lines.size && lines[i].start_with?(">")
          quote << lines[i].sub(/\A>\s?/, "")
          i += 1
        end
        out << "<blockquote>#{inline(quote.join(" "), &link)}</blockquote>"
      elsif line.strip.empty?
        i += 1
      else
        para = []
        while i < lines.size && !lines[i].strip.empty? && !lines[i].match?(/\A(```|\#{1,6}\s|\s*([-*]|\d+\.)\s|>)/)
          para << lines[i]
          i += 1
        end
        out << "<p>#{inline(para.join(" "), &link)}</p>"
      end
    end
    out.join("\n")
  end

  def self.esc(s)
    Rack::Utils.escape_html(s)
  end

  # code spans and wiki links are set aside (\0N\0) before the text is
  # escaped, then put back
  def self.inline(s, &link)
    kept = []
    keep = ->(html) { kept << html; "\u0000#{kept.size - 1}\u0000" }
    s = s.gsub(/`([^`]+)`/) { keep.call("<code>#{esc(Regexp.last_match(1))}</code>") }
    s = s.gsub(/\[\[([^\]]+)\]\]/) do
      name = Regexp.last_match(1)
      keep.call("<a href=\"#{esc(link.call(name))}\">#{esc(name)}</a>")
    end
    s = esc(s)
    s = s.gsub(/\[([^\]]+)\]\(([^)\s]+)\)/) do
      text = Regexp.last_match(1)
      url = Regexp.last_match(2)
      url.match?(/\A(https?:|mailto:|#|\.)/) ? "<a href=\"#{url}\">#{text}</a>" : text
    end
    s = s.gsub(/\*\*([^*]+)\*\*/) { "<strong>#{Regexp.last_match(1)}</strong>" }
    s = s.gsub(/\*([^*]+)\*/) { "<em>#{Regexp.last_match(1)}</em>" }
    s.gsub(/\u0000(\d+)\u0000/) { kept[Regexp.last_match(1).to_i] }
  end
end
