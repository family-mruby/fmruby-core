# The Rack env of one request, as the SPEC asks for it, made from what an
# HTTP request carries (the method, the request-target as sent, the
# headers, the body). The server here builds every env with it; it holds
# nothing of the server, so the browser's pseudo server (fmruby-web's
# FmrbWeb::RackApp) can make its env with the same code (doc/rack_server
# report n1, "sharing").
module FmrbRack
  # method: "GET"; target: the request-target as it came ("/a%20b?x=1", %XX
  # kept, or an absolute URL); headers: {name in lower case => value};
  # body: the bytes of the body ("" for none).
  # script_name: where the app is mounted (PATH_INFO is what follows it);
  # server_name, server_port: when the request has no Host header.
  # input, errors: rack.input and rack.errors when the caller has its own
  # (CRuby's StringIO in BINARY for the real rack); else this file's.
  def self.env_for(method, target, headers, body, script_name: "", scheme: "http",
                   server_name: "localhost", server_port: "80", input: nil, errors: nil)
    target = target.to_s
    # absolute-form (a proxy's request): keep the path and the query only
    if target.start_with?("http://") || target.start_with?("https://")
      s = target.index("/", target.index("//").to_i + 2)
      target = s ? target[s, target.length - s] : "/"
    end
    q = target.index("?")
    if q
      path = target[0, q]
      qs = target[q + 1, target.length - q - 1].to_s
    else
      path = target
      qs = ""
    end
    sn = script_name.to_s
    sn = sn[0, sn.length - 1] if sn.end_with?("/")
    if !sn.empty? && (path == sn || path.start_with?("#{sn}/"))
      path = path[sn.length, path.length - sn.length].to_s
    end
    path = "/#{path}" unless path.start_with?("/")
    host = headers["host"].to_s
    if host.empty?
      name = server_name.to_s
      port = server_port.to_s
    else
      c = host.rindex(":")
      if c && !host.end_with?("]")
        name = host[0, c]
        port = host[c + 1, host.length - c - 1].to_s
      else
        name = host
        port = scheme == "https" ? "443" : "80"
      end
    end
    body = body.to_s
    env = {
      "REQUEST_METHOD" => method.to_s.upcase,
      "SCRIPT_NAME" => sn,
      "PATH_INFO" => path,
      "QUERY_STRING" => qs,
      "SERVER_NAME" => name,
      "SERVER_PORT" => port,
      "SERVER_PROTOCOL" => "HTTP/1.1",
      "rack.url_scheme" => scheme,
      "rack.input" => input || Input.new(body),
      "rack.errors" => errors || ErrorStream.new,
      "rack.multithread" => false,
      "rack.multiprocess" => false,
      "rack.run_once" => false,
      "rack.hijack?" => false,
      "rack.response_finished" => []
    }
    headers.each do |k, v|
      k = k.to_s.downcase
      if k == "content-type"
        env["CONTENT_TYPE"] = v.to_s
      elsif k == "content-length"
        next
      else
        env["HTTP_#{k.upcase.tr('-', '_')}"] = v.to_s
      end
    end
    env["CONTENT_LENGTH"] = body.bytesize.to_s unless body.empty?
    env
  end

  # rack.input over the request's body (no StringIO in the VM): read, gets,
  # each, rewind, close
  class Input
    def initialize(bytes)
      @s = bytes
      @pos = 0
    end

    def size
      @s.bytesize
    end

    def read(length = nil, buffer = nil)
      n = @s.bytesize
      if length.nil?
        out = @pos >= n ? "" : @s.byteslice(@pos, n - @pos)
        @pos = n
      else
        return(length == 0 ? "" : nil) if @pos >= n
        out = @s.byteslice(@pos, length).to_s
        @pos += out.bytesize
      end
      if buffer
        buffer.replace(out)
        return buffer
      end
      out
    end

    def gets
      n = @s.bytesize
      return nil if @pos >= n
      i = @pos
      i += 1 while i < n && @s.getbyte(i) != 10
      i += 1 if i < n
      out = @s.byteslice(@pos, i - @pos)
      @pos = i
      out
    end

    def each
      while (line = gets)
        yield line
      end
    end

    def rewind
      @pos = 0
    end

    def close; end
  end

  # rack.errors: what an app writes there goes to the server's log (Log on
  # the machine, $stderr elsewhere)
  class ErrorStream
    def initialize(sink = nil)
      @sink = sink
    end

    def puts(*args)
      args.each { |a| write("#{a}\n") }
      nil
    end

    def write(s)
      line = s.to_s
      if @sink
        @sink.call(line.chomp)
      elsif Object.const_defined?(:Log)
        Log.warn(line.chomp)
      else
        $stderr.write(line)
      end
      line.bytesize
    end

    def flush
      self
    end

    # Not in the SPEC, but CRuby's rackup gives $stderr, and a Logger
    # (Sinatra's) takes what answers write and close for an IO rather than a
    # file name
    def close
      nil
    end
  end

  def self.array_body?(body)
    body.is_a?(Array) || body.respond_to?(:to_ary)
  end

  HEX_DIGITS = "0123456789abcdef"

  # The SHA-256 of the strings in parts as hex, nil when they are all empty
  # (MbedTLS::Digest on the machine, Digest::SHA256 elsewhere)
  def self.sha256_hex(parts)
    d = nil
    parts.each do |p|
      next if p.empty?
      d ||= _new_digest
      d.update(p)
    end
    return nil unless d
    return d.hexdigest if d.respond_to?(:hexdigest)
    bin = d.finish
    out = String.new
    i = 0
    n = bin.bytesize
    while i < n
      b = bin.getbyte(i)
      out << HEX_DIGITS[b >> 4] << HEX_DIGITS[b & 15]
      i += 1
    end
    out
  end

  def self._new_digest
    if Object.const_defined?(:MbedTLS)
      MbedTLS::Digest.new(:sha256)
    else
      Digest::SHA256.new
    end
  end
end
