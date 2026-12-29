# A small Rack: the parts of rack 3.2 a config.ru on this machine uses
# (doc/rack_server). Each class answers as rack's own does for what it
# implements -- the same status, headers and body -- so a config.ru written
# against these runs unchanged under CRuby's rackup with the real rack.
#
# What is here: Rack::Builder (use, run, map, parse_file), Rack::URLMap,
# Rack::Request (form and query parsing, no multipart), Rack::Response,
# Rack::Utils, Rack::Mime, Rack::Files, Rack::Static, Rack::ContentLength,
# Rack::ContentType, Rack::Head, Rack::MethodOverride and Rack::ETag.
#
# No Regexp: every match here is written out by hand, so that it stays light.
module Rack
  RELEASE = "3.2"
  # What this layer is, beside the rack release it follows
  FMRB_SUBSET = "Family mruby Rack subset"

  def self.release
    RELEASE
  end

  CONTENT_TYPE = "content-type"
  CONTENT_LENGTH = "content-length"
  CACHE_CONTROL = "cache-control"
  ETAG = "etag"
  PATH_INFO = "PATH_INFO"
  SCRIPT_NAME = "SCRIPT_NAME"
  REQUEST_METHOD = "REQUEST_METHOD"
  QUERY_STRING = "QUERY_STRING"
  RACK_INPUT = "rack.input"
  RACK_ERRORS = "rack.errors"
  HEAD = "HEAD"
  GET = "GET"
  POST = "POST"

  module Utils
    # rack's HTTP_STATUS_CODES, the ones an app here is likely to send
    HTTP_STATUS_CODES = {
      100 => "Continue", 101 => "Switching Protocols",
      200 => "OK", 201 => "Created", 202 => "Accepted", 204 => "No Content",
      206 => "Partial Content",
      301 => "Moved Permanently", 302 => "Found", 303 => "See Other",
      304 => "Not Modified", 307 => "Temporary Redirect", 308 => "Permanent Redirect",
      400 => "Bad Request", 401 => "Unauthorized", 403 => "Forbidden",
      404 => "Not Found", 405 => "Method Not Allowed", 406 => "Not Acceptable",
      408 => "Request Timeout", 409 => "Conflict", 410 => "Gone",
      411 => "Length Required", 413 => "Content Too Large",
      414 => "URI Too Long", 415 => "Unsupported Media Type",
      416 => "Range Not Satisfiable", 422 => "Unprocessable Content",
      429 => "Too Many Requests",
      500 => "Internal Server Error", 501 => "Not Implemented",
      502 => "Bad Gateway", 503 => "Service Unavailable"
    }

    SYMBOL_TO_STATUS_CODE = {
      ok: 200, created: 201, no_content: 204, moved_permanently: 301, found: 302,
      see_other: 303, not_modified: 304, bad_request: 400, forbidden: 403,
      not_found: 404, method_not_allowed: 405, unprocessable_content: 422,
      unprocessable_entity: 422, internal_server_error: 500
    }

    # 1xx, 204 and 304 carry no body
    def self.status_with_no_entity_body?(status)
      s = status.to_i
      (s >= 100 && s < 200) || s == 204 || s == 304
    end

    def self.status_code(status)
      return SYMBOL_TO_STATUS_CODE[status] || 500 if status.is_a?(Symbol)
      status.to_i
    end

    HEX = "0123456789ABCDEF"

    # URI.encode_www_form_component: *-._0-9A-Za-z as they are, space as +
    def self.escape(s)
      _escape(s.to_s, true)
    end

    # As escape, with %20 for a space (rack's escape_path keeps / too)
    def self.escape_path(s)
      _escape(s.to_s, false)
    end

    def self._escape(s, form)
      out = String.new
      i = 0
      n = s.bytesize
      while i < n
        b = s.getbyte(i)
        if (b >= 48 && b <= 57) || (b >= 65 && b <= 90) || (b >= 97 && b <= 122) ||
           b == 42 || b == 45 || b == 46 || b == 95 || (!form && (b == 47 || b == 126))
          out << b.chr
        elsif b == 32 && form
          out << "+"
        else
          out << "%" << HEX[b >> 4] << HEX[b & 15]
        end
        i += 1
      end
      _utf8(out)
    end

    # URI.decode_www_form_component: + is a space, %XX a byte
    def self.unescape(s)
      _unescape(s.to_s, true)
    end

    # %XX only (a path: + stays)
    def self.unescape_path(s)
      _unescape(s.to_s, false)
    end

    def self._hex(b)
      return b - 48 if b >= 48 && b <= 57
      return b - 55 if b >= 65 && b <= 70
      return b - 87 if b >= 97 && b <= 102
      -1
    end

    def self._unescape(s, form)
      return s if s.index("%").nil? && (!form || s.index("+").nil?)
      bytes = []
      i = 0
      n = s.bytesize
      while i < n
        b = s.getbyte(i)
        if b == 37 && i + 2 < n
          h = _hex(s.getbyte(i + 1))
          l = _hex(s.getbyte(i + 2))
          if h >= 0 && l >= 0
            bytes << ((h << 4) | l)
            i += 3
            next
          end
          bytes << b
        elsif b == 43 && form
          bytes << 32
        else
          bytes << b
        end
        i += 1
      end
      _utf8_from_bytes(bytes)
    end

    # The bytes as a UTF-8 string. Each whole UTF-8 character goes in by its
    # code point (Integer#chr("UTF-8")): on the VM a byte over 0x7F added by
    # itself makes the whole string read as bytes, and String#length then
    # counts bytes. A byte that starts no character goes in as it is.
    def self._utf8_from_bytes(bytes)
      out = String.new
      i = 0
      n = bytes.size
      while i < n
        b = bytes[i]
        if b < 0x80
          out << b.chr
          i += 1
          next
        end
        len = b >= 0xF0 ? 4 : (b >= 0xE0 ? 3 : (b >= 0xC2 ? 2 : 0))
        cp = len == 4 ? (b & 0x07) : (len == 3 ? (b & 0x0F) : (b & 0x1F))
        ok = len > 0 && i + len <= n
        j = 1
        while ok && j < len
          c = bytes[i + j]
          ok = false if c < 0x80 || c > 0xBF
          cp = (cp << 6) | (c & 0x3F)
          j += 1
        end
        ok = false if ok && (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
        if ok
          out << cp.chr("UTF-8")
          i += len
        else
          out << b.chr
          i += 1
        end
      end
      _utf8(out)
    end

    # Bytes made one by one are binary on CRuby; the VM has no encodings
    def self._utf8(s)
      s.respond_to?(:force_encoding) ? s.force_encoding("UTF-8") : s
    end

    # CGI.escapeHTML: & < > " '. The text between them is copied in slices
    # (not byte by byte: see _utf8_from_bytes).
    def self.escape_html(string)
      s = string.to_s
      return s unless s.index("&") || s.index("<") || s.index(">") || s.index("\"") || s.index("'")
      out = String.new
      i = 0
      from = 0
      n = s.bytesize
      while i < n
        b = s.getbyte(i)
        rep = case b
              when 38 then "&amp;"
              when 60 then "&lt;"
              when 62 then "&gt;"
              when 34 then "&quot;"
              when 39 then "&#39;"
              end
        if rep
          out << s.byteslice(from, i - from) if i > from
          out << rep
          from = i + 1
        end
        i += 1
      end
      out << s.byteslice(from, n - from) if n > from
      out
    end

    # A flat query: a name given twice has an Array of its values
    def self.parse_query(qs, separator = "&")
      params = {}
      _pairs(qs, separator) do |k, v|
        if params.key?(k)
          cur = params[k]
          params[k] = [cur] unless cur.is_a?(Array)
          params[k] << v
        else
          params[k] = v
        end
      end
      params
    end

    # rack's nested query: a[]=1&a[]=2 is {"a" => ["1", "2"]}, u[city]=x is
    # {"u" => {"city" => "x"}}
    def self.parse_nested_query(qs, separator = "&")
      params = {}
      _pairs(qs, separator) { |k, v| normalize_params(params, k, v) }
      params
    end

    def self._pairs(qs, separator)
      return if qs.nil? || qs.empty?
      parts = qs.to_s.split(separator)
      i = 0
      while i < parts.size
        p = parts[i]
        i += 1
        next if p.empty?
        eq = p.index("=")
        if eq
          k = unescape(p[0, eq])
          v = unescape(p[eq + 1, p.length - eq - 1].to_s)
        else
          k = unescape(p)
          v = nil
        end
        yield k, v
      end
    end

    def self.normalize_params(params, name, v)
      i = name.index("[")
      if i.nil? || i == 0
        params[name] = v
        return params
      end
      k = name[0, i]
      after = name[i, name.length - i]
      if after == "[]"
        list = params[k]
        list = params[k] = [] unless list.is_a?(Array)
        list << v
      elsif after.start_with?("[]")
        child = after[2, after.length - 2]
        list = params[k]
        list = params[k] = [] unless list.is_a?(Array)
        last = list[-1]
        ckey = child[1, (child.index("]") || child.length) - 1].to_s
        if last.is_a?(Hash) && !last.key?(ckey)
          normalize_params(last, ckey + child[ckey.length + 2, child.length].to_s, v)
        else
          list << normalize_params({}, ckey + child[ckey.length + 2, child.length].to_s, v)
        end
      else
        j = after.index("]")
        unless j
          params[name] = v
          return params
        end
        sub = after[1, j - 1]
        rest = after[j + 1, after.length - j - 1].to_s
        h = params[k]
        h = params[k] = {} unless h.is_a?(Hash)
        normalize_params(h, sub + rest, v)
      end
      params
    end

    def self.build_query(params)
      out = []
      params.each do |k, v|
        if v.is_a?(Array)
          v.each { |x| out << "#{escape(k)}=#{escape(x)}" }
        elsif v.nil?
          out << escape(k)
        else
          out << "#{escape(k)}=#{escape(v)}"
        end
      end
      out.join("&")
    end

    # The path without empty, "." and ".." parts (rack's clean_path_info)
    def self.clean_path_info(path_info)
      parts = path_info.split("/")
      clean = []
      i = 0
      while i < parts.size
        part = parts[i]
        i += 1
        next if part.empty? || part == "."
        part == ".." ? clean.pop : clean << part
      end
      clean.unshift("") if path_info.start_with?("/")
      out = clean.join("/")
      out = "/" if out.empty? && path_info.start_with?("/")
      out
    end

    # rack's get_byte_ranges: nil when there is no usable Range, [] when
    # none can be satisfied, else [[first, last], ...]
    def self.get_byte_ranges(http_range, size)
      return nil if size == 0
      return nil unless http_range
      at = http_range.index("bytes=")
      return nil unless at
      spec = http_range[at + 6, http_range.length - at - 6]
      semi = spec.index(";")
      spec = spec[0, semi] if semi
      ranges = []
      list = spec.split(",")
      i = 0
      while i < list.size
        r = list[i].strip
        i += 1
        return nil unless r.index("-")
        dash = r.index("-")
        a = r[0, dash]
        b = r[dash + 1, r.length - dash - 1].to_s
        if a.empty?
          return nil if b.empty?
          r0 = size - b.to_i
          r0 = 0 if r0 < 0
          r1 = size - 1
        else
          r0 = a.to_i
          if b.empty?
            r1 = size - 1
          else
            r1 = b.to_i
            return nil if r1 < r0
            r1 = size - 1 if r1 >= size
          end
        end
        ranges << [r0, r1] if r0 <= r1
      end
      ranges
    end
  end

  module Mime
    MIME_TYPES = {
      ".bmp" => "image/bmp", ".css" => "text/css", ".csv" => "text/csv",
      ".gif" => "image/gif", ".htm" => "text/html", ".html" => "text/html",
      ".ico" => "image/vnd.microsoft.icon", ".jpeg" => "image/jpeg",
      ".jpg" => "image/jpeg", ".js" => "text/javascript", ".json" => "application/json",
      ".md" => "text/markdown", ".mjs" => "text/javascript", ".mp3" => "audio/mpeg",
      ".pdf" => "application/pdf", ".png" => "image/png", ".rb" => "text/x-script.ruby",
      ".ru" => "text/x-script.ruby", ".svg" => "image/svg+xml", ".ttf" => "font/ttf",
      ".txt" => "text/plain", ".wasm" => "application/wasm", ".wav" => "audio/x-wav",
      ".webp" => "image/webp", ".woff" => "font/woff", ".woff2" => "font/woff2",
      ".xml" => "application/xml", ".zip" => "application/zip"
    }

    def self.mime_type(ext, fallback = "application/octet-stream")
      MIME_TYPES[ext.to_s.downcase] || fallback
    end
  end

  # use, run and map, as rack's Builder puts them together
  class Builder
    # A config.ru: its text run in a new Builder, and the app it makes
    def self.parse_file(path)
      new_from_string(File.read(path), path)
    end

    def self.load_file(path)
      parse_file(path)
    end

    def self.new_from_string(builder_script, path = "(rackup)")
      builder = new
      builder.instance_eval(builder_script, path, 1)
      builder.to_app
    end

    def self.app(default_app = nil, &block)
      new(default_app, &block).to_app
    end

    def initialize(default_app = nil, &block)
      @use = []
      @map = nil
      @run = default_app
      instance_eval(&block) if block
    end

    def use(middleware, *args, &block)
      if @map
        mapping = @map
        @map = nil
        @use << lambda { |app| generate_map(app, mapping) }
      end
      @use << lambda { |app| middleware.new(app, *args, &block) }
    end

    def run(app = nil, &block)
      raise ArgumentError, "Both app and block given!" if app && block
      @run = app || block
    end

    def map(path, &block)
      @map ||= {}
      @map[path] = block
    end

    # Not used here; kept so a config.ru written for rack reads
    def warmup(prc = nil, &block); end

    def freeze_app; end

    def to_app
      app = @map ? generate_map(@run, @map) : @run
      raise "missing run or map statement" unless app
      i = @use.size - 1
      while i >= 0
        app = @use[i].call(app)
        i -= 1
      end
      app
    end

    def call(env)
      to_app.call(env)
    end

    private

    def generate_map(default_app, mapping)
      mapped = default_app ? { "/" => default_app } : {}
      mapping.each { |r, b| mapped[r] = self.class.new(default_app, &b).to_app }
      URLMap.new(mapped)
    end
  end

  # Paths to apps: the longest matching location wins, its part of the path
  # moves from PATH_INFO to SCRIPT_NAME (only by path: no host in a location)
  class URLMap
    def initialize(map = {})
      remap(map)
    end

    def remap(map)
      list = []
      map.each do |location, app|
        loc = location.to_s
        loc = loc[0, loc.length - 1] while loc.end_with?("/")
        list << [loc, app]
      end
      @mapping = list.sort { |a, b| b[0].length <=> a[0].length }
    end

    def call(env)
      path = env[PATH_INFO].to_s
      script_name = env[SCRIPT_NAME]
      begin
        i = 0
        while i < @mapping.size
          location, app = @mapping[i]
          i += 1
          next unless path.start_with?(location)
          rest = path[location.length, path.length - location.length].to_s
          next unless rest.empty? || rest.start_with?("/")
          env[SCRIPT_NAME] = script_name.to_s + location
          env[PATH_INFO] = rest
          return app.call(env)
        end
        [404, { CONTENT_TYPE => "text/plain", "x-cascade" => "pass" }, ["Not Found: #{path}"]]
      ensure
        env[PATH_INFO] = path
        env[SCRIPT_NAME] = script_name
      end
    end
  end

  class Request
    FORM_DATA_MEDIA_TYPES = ["application/x-www-form-urlencoded", "multipart/form-data"]

    attr_reader :env

    def initialize(env)
      @env = env
    end

    def get_header(name); @env[name]; end
    def set_header(name, v); @env[name] = v; end
    def has_header?(name); @env.key?(name); end
    def delete_header(name); @env.delete(name); end
    def fetch_header(name)
      return @env[name] if @env.key?(name)
      return yield(name) if block_given?
      raise KeyError, "key not found: #{name}"
    end

    def request_method; @env[REQUEST_METHOD]; end
    def path_info; @env[PATH_INFO].to_s; end
    def path_info=(s); @env[PATH_INFO] = s.to_s; end
    def script_name; @env[SCRIPT_NAME].to_s; end
    def script_name=(s); @env[SCRIPT_NAME] = s.to_s; end
    def query_string; @env[QUERY_STRING].to_s; end
    def body; @env[RACK_INPUT]; end
    def scheme; @env["rack.url_scheme"] || "http"; end
    def ssl?; scheme == "https"; end
    def user_agent; @env["HTTP_USER_AGENT"]; end
    def referer; @env["HTTP_REFERER"]; end
    alias referrer referer
    def ip; @env["REMOTE_ADDR"]; end
    def xhr?; @env["HTTP_X_REQUESTED_WITH"] == "XMLHttpRequest"; end

    def get?; request_method == GET; end
    def post?; request_method == POST; end
    def head?; request_method == HEAD; end
    def put?; request_method == "PUT"; end
    def patch?; request_method == "PATCH"; end
    def delete?; request_method == "DELETE"; end
    def options?; request_method == "OPTIONS"; end

    def content_type
      ct = @env["CONTENT_TYPE"]
      ct.nil? || ct.empty? ? nil : ct
    end

    def media_type
      ct = content_type
      return nil unless ct
      semi = ct.index(";")
      (semi ? ct[0, semi] : ct).strip.downcase
    end

    def media_type_params
      ct = content_type
      out = {}
      return out unless ct
      parts = ct.split(";")
      i = 1
      while i < parts.size
        kv = parts[i].strip
        i += 1
        eq = kv.index("=")
        next unless eq
        v = kv[eq + 1, kv.length - eq - 1].to_s
        v = v[1, v.length - 2] if v.start_with?("\"") && v.end_with?("\"") && v.length >= 2
        out[kv[0, eq].downcase] = v
      end
      out
    end

    def content_charset
      media_type_params["charset"]
    end

    def content_length
      @env["CONTENT_LENGTH"]
    end

    def host_with_port
      h = @env["HTTP_HOST"]
      return h if h && !h.empty?
      port = @env["SERVER_PORT"].to_s
      name = @env["SERVER_NAME"].to_s
      default = scheme == "https" ? "443" : "80"
      port.empty? || port == default ? name : "#{name}:#{port}"
    end

    def host
      h = host_with_port
      c = h.index(":")
      c ? h[0, c] : h
    end

    def port
      h = host_with_port
      c = h.index(":")
      return h[c + 1, h.length - c - 1].to_i if c
      p = @env["SERVER_PORT"].to_s
      p.empty? ? (ssl? ? 443 : 80) : p.to_i
    end

    def base_url
      "#{scheme}://#{host_with_port}"
    end

    def path
      script_name + path_info
    end

    def fullpath
      query_string.empty? ? path : "#{path}?#{query_string}"
    end

    def url
      base_url + fullpath
    end

    def form_data?
      type = media_type
      meth = @env["rack.methodoverride.original_method"] || @env[REQUEST_METHOD]
      (meth == POST && type.nil?) || FORM_DATA_MEDIA_TYPES.include?(type)
    end

    def parseable_data?
      FORM_DATA_MEDIA_TYPES.include?(media_type)
    end

    def GET
      if @env["rack.request.query_string"] == query_string && @env["rack.request.query_hash"]
        return @env["rack.request.query_hash"]
      end
      h = Utils.parse_nested_query(query_string)
      @env["rack.request.query_string"] = query_string
      @env["rack.request.query_hash"] = h
      h
    end

    def POST
      return @env["rack.request.form_hash"] if @env["rack.request.form_hash"]
      input = @env[RACK_INPUT]
      raise "Missing rack.input" unless input
      h = {}
      if form_data? || parseable_data?
        if media_type == "multipart/form-data"
          raise NotImplementedError, "multipart/form-data is not taken by this Rack"
        end
        input.rewind if input.respond_to?(:rewind)
        h = Utils.parse_nested_query(input.read.to_s)
        input.rewind if input.respond_to?(:rewind)
      end
      @env["rack.request.form_hash"] = h
      h
    end

    def params
      self.GET.merge(self.POST)
    end

    def [](key)
      params[key.to_s]
    end

    def cookies
      out = {}
      raw = @env["HTTP_COOKIE"].to_s
      return out if raw.empty?
      raw.split(";").each do |c|
        c = c.strip
        eq = c.index("=")
        next unless eq
        k = c[0, eq]
        out[k] = Utils.unescape(c[eq + 1, c.length - eq - 1].to_s) unless out.key?(k)
      end
      out
    end
  end

  # A response built up and finished into [status, headers, body]
  class Response
    attr_accessor :status
    attr_reader :headers, :body

    def self.[](status, headers, body)
      new(body, status, headers)
    end

    def initialize(body = nil, status = 200, headers = {})
      @status = Utils.status_code(status)
      @headers = {}
      headers.each { |k, v| @headers[k.to_s.downcase] = v }
      @body = []
      @length = 0
      if body.nil?
        # nothing yet
      elsif body.is_a?(String)
        write(body)
      elsif body.respond_to?(:each)
        body.each { |part| write(part.to_s) }
      end
      yield self if block_given?
    end

    def write(chunk)
      s = chunk.to_s
      @body << s
      @length += s.bytesize
      @headers[CONTENT_LENGTH] = @length.to_s
      s
    end

    def finish
      if Utils.status_with_no_entity_body?(@status)
        @headers.delete(CONTENT_TYPE)
        @headers.delete(CONTENT_LENGTH)
        [@status, @headers, []]
      else
        [@status, @headers, @body]
      end
    end
    alias to_a finish

    def each(&block)
      @body.each(&block)
    end

    def [](name); @headers[name.to_s.downcase]; end
    def []=(name, v); @headers[name.to_s.downcase] = v; end
    def get_header(name); @headers[name.to_s.downcase]; end
    def set_header(name, v); @headers[name.to_s.downcase] = v; end
    def has_header?(name); @headers.key?(name.to_s.downcase); end
    def delete_header(name); @headers.delete(name.to_s.downcase); end
    def content_type; @headers[CONTENT_TYPE]; end
    def content_type=(v); @headers[CONTENT_TYPE] = v; end
    def location; @headers["location"]; end
    def location=(v); @headers["location"] = v; end

    def redirect(target, status = 302)
      @status = status
      @headers["location"] = target
    end

    def ok?; @status == 200; end
    def not_found?; @status == 404; end
  end

  # rack's Rack::Files: a file under root, whole or one range of it. The body
  # gives the file in 8 KB pieces, so a server writes it out as it reads.
  class Files
    ALLOWED_VERBS = ["GET", "HEAD", "OPTIONS"]
    ALLOW_HEADER = "GET, HEAD, OPTIONS"

    attr_reader :root

    def initialize(root, headers = {}, default_mime = "text/plain")
      @root = root ? File.expand_path(root.to_s) : nil
      @headers = headers
      @default_mime = default_mime
    end

    def call(env)
      res = get(env)
      if env[REQUEST_METHOD] == HEAD
        b = res[2]
        b.close if b.respond_to?(:close)
        res = [res[0], res[1], []]
      end
      res
    end

    def get(env)
      request = Request.new(env)
      unless ALLOWED_VERBS.include?(request.request_method)
        return fail(405, "Method Not Allowed", { "allow" => ALLOW_HEADER })
      end
      path_info = Utils.unescape_path(request.path_info)
      return fail(400, "Bad Request") if path_info.index("\0")
      clean = Utils.clean_path_info(path_info)
      path = File.join(@root.to_s, clean)
      if File.file?(path)
        serving(request, path)
      else
        fail(404, "File not found: #{path_info}")
      end
    end

    def serving(request, path)
      if request.options?
        return [200, { "allow" => ALLOW_HEADER, CONTENT_LENGTH => "0" }, []]
      end
      headers = {}
      mime = Mime.mime_type(File.extname(path), @default_mime)
      headers[CONTENT_TYPE] = mime if mime
      @headers.each { |k, v| headers[k] = v } if @headers
      size = File.size(path)
      status = 200
      first = 0
      last = size - 1
      ranges = Utils.get_byte_ranges(request.get_header("HTTP_RANGE"), size)
      if ranges && ranges.empty?
        res = fail(416, "Byte range unsatisfiable")
        res[1]["content-range"] = "bytes */#{size}"
        return res
      elsif ranges && ranges.size == 1
        first, last = ranges[0]
        headers["content-range"] = "bytes #{first}-#{last}/#{size}"
        status = 206
      elsif ranges
        # several ranges (multipart/byteranges): the whole file instead
        ranges = nil
      end
      headers[CONTENT_LENGTH] = (last - first + 1).to_s
      body = request.head? ? [] : FileBody.new(path, first, last)
      [status, headers, body]
    end

    def fail(status, body, headers = {})
      body += "\n"
      h = { CONTENT_TYPE => "text/plain", CONTENT_LENGTH => body.bytesize.to_s, "x-cascade" => "pass" }
      headers.each { |k, v| h[k] = v }
      [status, h, [body]]
    end

    # The bytes first..last of a file, read 8 KB at a time
    class FileBody
      CHUNK = 8192

      def initialize(path, first, last)
        @path = path
        @first = first
        @last = last
      end

      def each
        File.open(@path, "rb") do |f|
          f.seek(@first) if @first > 0
          remaining = @last - @first + 1
          while remaining > 0
            part = f.read(remaining < CHUNK ? remaining : CHUNK)
            break if part.nil? || part.empty?
            remaining -= part.bytesize
            yield part
          end
        end
      end

      def bytesize
        @last - @first + 1
      end

      def close; end
    end
  end

  # rack's Rack::Static: the paths under urls from the files under root,
  # index for a path ending in /, header_rules (:all, a String prefix, an
  # Array of extensions, :fonts) on what it serves; the rest goes to the app
  class Static
    def initialize(app, options = {})
      @app = app
      urls = options[:urls] || ["/favicon.ico"]
      if urls.is_a?(Array)
        @urls = urls.map { |u| [u, u.end_with?("/") ? u : "#{u}/"] }
      else
        @urls = urls
      end
      @index = options[:index]
      @cascade = options[:cascade]
      root = options[:root] || Dir.pwd
      @header_rules = options[:header_rules] || []
      if options[:cache_control]
        @header_rules = [[:all, { CACHE_CONTROL => options[:cache_control] }]] + @header_rules
      end
      @file_server = Files.new(root)
    end

    def route_file(path)
      return false unless @urls.is_a?(Array)
      i = 0
      while i < @urls.size
        url, slash = @urls[i]
        return true if path == url || path.start_with?(slash)
        i += 1
      end
      false
    end

    def add_index_root?(path)
      @index && route_file(path) && path.end_with?("/")
    end

    def overwrite_file_path(path)
      (@urls.is_a?(Hash) && @urls.key?(path)) || add_index_root?(path)
    end

    def can_serve(path)
      route_file(path) || overwrite_file_path(path)
    end

    def call(env)
      path = env[PATH_INFO].to_s
      actual = Utils.clean_path_info(Utils.unescape_path(path))
      return @app.call(env) unless can_serve(actual)
      if overwrite_file_path(path)
        env[PATH_INFO] = add_index_root?(path) ? path + @index : @urls[path]
      end
      path = env[PATH_INFO]
      response = @file_server.call(env)
      return @app.call(env) if @cascade && response[0] == 404
      headers = response[1]
      rules = applicable_rules(path)
      rules.each { |r| r[1].each { |field, content| headers[field] = content } }
      response
    end

    def applicable_rules(path)
      path = Utils.clean_path_info(Utils.unescape_path(path))
      out = []
      @header_rules.each do |rule|
        r = rule[0]
        hit = if r == :all
                true
              elsif r == :fonts
                ext_in?(path, ["ttf", "otf", "eot", "woff2", "woff", "svg"])
              elsif r.is_a?(String)
                path.start_with?(r) || path.start_with?("/" + r)
              elsif r.is_a?(Array)
                ext_in?(path, r)
              else
                false
              end
        out << rule if hit
      end
      out
    end

    def ext_in?(path, exts)
      exts.each { |e| return true if path.end_with?(".#{e}") }
      false
    end
  end

  # content-length on a body of strings it can count (not for 1xx, 204, 304)
  class ContentLength
    def initialize(app)
      @app = app
    end

    def call(env)
      response = @app.call(env)
      status, headers, body = response
      if !Utils.status_with_no_entity_body?(status) && !headers[CONTENT_LENGTH] &&
         !headers["transfer-encoding"] && FmrbRack.array_body?(body)
        body = body.to_a
        response[2] = body
        n = 0
        body.each { |s| n += s.bytesize }
        headers[CONTENT_LENGTH] = n.to_s
      end
      response
    end
  end

  # a content-type for an answer that has none
  class ContentType
    def initialize(app, content_type = "text/html")
      @app = app
      @content_type = content_type
    end

    def call(env)
      response = @app.call(env)
      status, headers, _ = response
      unless Utils.status_with_no_entity_body?(status)
        headers[CONTENT_TYPE] = @content_type unless headers[CONTENT_TYPE]
      end
      response
    end
  end

  # HEAD: the GET's answer without its body
  class Head
    def initialize(app)
      @app = app
    end

    def call(env)
      response = @app.call(env)
      if env[REQUEST_METHOD] == HEAD
        body = response[2]
        body.close if body.respond_to?(:close)
        response[2] = []
      end
      response
    end
  end

  # A POST that says it is another method (_method in the form, or the
  # X-HTTP-Method-Override header)
  class MethodOverride
    HTTP_METHODS = ["GET", "HEAD", "PUT", "POST", "DELETE", "OPTIONS", "PATCH", "LINK", "UNLINK"]
    METHOD_OVERRIDE_PARAM_KEY = "_method"
    HTTP_METHOD_OVERRIDE_HEADER = "HTTP_X_HTTP_METHOD_OVERRIDE"
    ALLOWED_METHODS = ["POST"]

    def initialize(app)
      @app = app
    end

    def call(env)
      if ALLOWED_METHODS.include?(env[REQUEST_METHOD])
        method = method_override(env)
        if HTTP_METHODS.include?(method)
          env["rack.methodoverride.original_method"] = env[REQUEST_METHOD]
          env[REQUEST_METHOD] = method
        end
      end
      @app.call(env)
    end

    def method_override(env)
      req = Request.new(env)
      m = nil
      if req.form_data? || req.parseable_data?
        begin
          m = req.POST[METHOD_OVERRIDE_PARAM_KEY]
        rescue NotImplementedError
          m = nil
        end
      end
      (m || env[HTTP_METHOD_OVERRIDE_HEADER]).to_s.upcase
    end
  end

  # A weak etag (the first 32 hex digits of the body's SHA-256) on a 200 or
  # 201 whose body is an Array, and cache-control with it
  class ETag
    DEFAULT_CACHE_CONTROL = "max-age=0, private, must-revalidate"

    def initialize(app, no_cache_control = nil, cache_control = DEFAULT_CACHE_CONTROL)
      @app = app
      @cache_control = cache_control
      @no_cache_control = no_cache_control
    end

    def call(env)
      response = @app.call(env)
      status, headers, body = response
      digest = nil
      if (status == 200 || status == 201) && FmrbRack.array_body?(body) &&
         !headers.key?(ETAG) && !headers.key?("last-modified")
        body = body.to_a
        digest = FmrbRack.sha256_hex(body)
        digest = digest[0, 32] if digest
        headers[ETAG] = "W/\"#{digest}\"" if digest
        response[2] = body
      end
      unless headers[CACHE_CONTROL]
        if digest
          headers[CACHE_CONTROL] = @cache_control if @cache_control
        else
          headers[CACHE_CONTROL] = @no_cache_control if @no_cache_control
        end
      end
      response
    end
  end
end
