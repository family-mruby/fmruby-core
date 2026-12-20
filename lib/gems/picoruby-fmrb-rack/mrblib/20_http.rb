# A small HTTP/1.1 server for a Rack app, driven by polling: the app that
# owns it calls poll from its on_update, and poll never waits. Every
# connection is read as its bytes come (a browser opens connections it
# sends nothing on for a while), one request per connection, answered with
# `connection: close`. One request is handled at a time (one VM).
#
#   server = FmrbRack::HTTPServer.new(app, port: 8080, log: ->(line) { ... })
#   server.start
#   server.poll   # from on_update; true while connections are open
#   server.stop
#
# A request the server cannot read is answered 400 (413 for a body over
# max_body, 501 for a chunked one); an exception in the app is answered 500
# and logged, and the server goes on.
module FmrbRack
  class HTTPServer
    MAX_HEADER = 16384
    READ_CHUNK = 4096
    ACCEPT_PER_POLL = 8

    attr_reader :port, :requests

    # log: called with one line per request and per problem
    # socket_class: the listening socket's class (TCPServer)
    def initialize(app, port: 8080, host: nil, log: nil, max_body: 1048576,
                   idle_ms: 10000, socket_class: nil)
      @app = app
      @port = port
      @host = host
      @log = log
      @max_body = max_body
      @idle_ms = idle_ms
      @socket_class = socket_class
      @server = nil
      @conns = []
      @requests = 0
    end

    # A failed listen is tried again a few times: on the Linux simulation
    # bind() can come back EINTR (the FreeRTOS port's scheduler signals),
    # which the socket gem reports as a failure like a port in use.
    START_TRIES = 5

    def start
      klass = @socket_class || TCPServer
      tries = 0
      begin
        @server = klass.new(@host, @port)
      rescue StandardError
        tries += 1
        raise if tries >= START_TRIES
        FmrbRack.pause_ms(50)
        retry
      end
      self
    end

    def running?
      !@server.nil?
    end

    def stop
      @conns.each { |c| close_quietly(c[:sock]) }
      @conns = []
      if @server
        begin
          @server.close
        rescue StandardError
          nil
        end
      end
      @server = nil
    end

    def busy?
      !@conns.empty?
    end

    # Accept what is waiting, read what has come, answer what is complete.
    # True while connections are open (call again soon).
    def poll
      return false unless @server
      n = 0
      while n < ACCEPT_PER_POLL
        sock = @server.accept_nonblock
        break unless sock
        @conns << { sock: sock, buf: String.new, t0: FmrbRack.now_ms, head: nil, continued: false }
        n += 1
      end
      i = 0
      while i < @conns.size
        c = @conns[i]
        if step(c)
          i += 1
        else
          close_quietly(c[:sock])
          @conns.delete_at(i)
        end
      end
      !@conns.empty?
    end

    private

    # Read what this connection has; answer when its request is complete.
    # False when the connection is done (answered, closed, timed out).
    def step(c)
      sock = c[:sock]
      eof = false
      while true
        begin
          data = sock.read_nonblock(READ_CHUNK)
        rescue EOFError
          eof = true
          break
        rescue StandardError
          eof = true
          break
        end
        break if data.nil? || data.empty?
        c[:buf] << data
        break if c[:buf].bytesize > MAX_HEADER + @max_body
      end
      unless c[:head]
        head = parse_head(c)
        if head == :incomplete
          if c[:buf].bytesize > MAX_HEADER
            answer_error(sock, 431, "Request Header Fields Too Large")
            return false
          end
          return false if eof
          return !idle?(c)
        end
        if head.is_a?(Array)
          answer_error(sock, head[0], head[1])
          return false
        end
        c[:head] = head
      end
      head = c[:head]
      need = head[:body_at] + head[:length]
      if c[:buf].bytesize < need
        if head[:expect] && !c[:continued]
          c[:continued] = true
          write_all(sock, "HTTP/1.1 100 Continue\r\n\r\n")
        end
        return false if eof
        return !idle?(c)
      end
      body = head[:length] > 0 ? c[:buf].byteslice(head[:body_at], head[:length]) : ""
      handle(sock, head, body, c[:t0])
      false
    end

    def idle?(c)
      if FmrbRack.now_ms - c[:t0] > @idle_ms
        log("closed an idle connection")
        return true
      end
      false
    end

    # The request line and headers, once the blank line after them is in.
    # :incomplete, a Hash, or [status, reason] for a request to refuse.
    def parse_head(c)
      buf = c[:buf]
      at = FmrbRack.find_blank_line(buf)
      return :incomplete unless at
      text = buf.byteslice(0, at)
      lines = text.split("\r\n")
      line = lines[0].to_s
      parts = line.split(" ")
      return [400, "Bad Request"] unless parts.size == 3
      method, target, version = parts
      return [400, "Bad Request"] unless version.start_with?("HTTP/1.")
      return [400, "Bad Request"] unless FmrbRack.token?(method)
      return [400, "Bad Request"] unless target.start_with?("/") || target.start_with?("http://") ||
                                         target.start_with?("https://") || target == "*"
      headers = {}
      i = 1
      while i < lines.size
        l = lines[i]
        i += 1
        colon = l.index(":")
        return [400, "Bad Request"] unless colon && colon > 0
        name = l[0, colon].downcase
        return [400, "Bad Request"] unless FmrbRack.token?(name)
        value = l[colon + 1, l.length - colon - 1].to_s.strip
        if headers.key?(name)
          headers[name] = "#{headers[name]}#{name == 'cookie' ? '; ' : ', '}#{value}"
        else
          headers[name] = value
        end
      end
      return [501, "Not Implemented"] if headers["transfer-encoding"]
      length = 0
      if headers.key?("content-length")
        cl = headers["content-length"]
        return [400, "Bad Request"] unless FmrbRack.digits?(cl)
        length = cl.to_i
        return [413, "Content Too Large"] if length > @max_body
      end
      expect = headers["expect"].to_s.downcase == "100-continue"
      { method: method, target: target, headers: headers, body_at: at + 4, length: length, expect: expect }
    end

    def handle(sock, head, body, t0)
      @requests += 1
      method = head[:method]
      # the page's server (the browser build) mounts the app under a path
      sn = @server.respond_to?(:script_name) ? @server.script_name : ""
      env = FmrbRack.env_for(method, head[:target], head[:headers], body,
                             script_name: sn, server_name: "localhost", server_port: @port.to_s,
                             errors: ErrorStream.new(@log))
      begin
        env["REMOTE_ADDR"] = sock.remote_host.to_s
      rescue StandardError
        env["REMOTE_ADDR"] = ""
      end
      begin
        status, headers, rbody = @app.call(env)
        status = status.to_i
      rescue Exception => e
        log("500 #{method} #{head[:target]}: #{e.class}: #{e.message}")
        bt = e.backtrace
        log("  at #{bt[0]}") if bt && bt[0]
        answer_error(sock, 500, "Internal Server Error")
        return
      end
      sent = 0
      begin
        sent = write_response(sock, method, status, headers || {}, rbody)
      rescue StandardError => e
        log("write failed: #{e.message}")
      ensure
        rbody.close if rbody.respond_to?(:close)
      end
      log("#{method} #{head[:target]} #{status} #{sent}B #{FmrbRack.now_ms - t0}ms")
    end

    def write_response(sock, method, status, headers, body)
      reason = Rack::Utils::HTTP_STATUS_CODES[status] || "Unknown"
      out = String.new
      out << "HTTP/1.1 #{status} #{reason}\r\n"
      # 1xx, 204, 304 (both racks know these; the real one has no method)
      no_body = (status >= 100 && status < 200) || status == 204 || status == 304
      has_length = false
      headers.each do |k, v|
        name = k.to_s.downcase
        next if name == "connection" || name.start_with?("rack.")
        has_length = true if name == "content-length"
        values = v.is_a?(Array) ? v : v.to_s.split("\n")
        values.each { |one| out << "#{name}: #{one}\r\n" }
      end
      parts = nil
      if !has_length && !no_body && FmrbRack.array_body?(body)
        parts = body.to_a
        n = 0
        parts.each { |s| n += s.to_s.bytesize }
        out << "content-length: #{n}\r\n"
      end
      out << "connection: close\r\n\r\n"
      write_all(sock, out)
      return 0 if method == "HEAD" || no_body
      sent = 0
      if parts
        parts.each do |s|
          s = s.to_s
          next if s.empty?
          write_all(sock, s)
          sent += s.bytesize
        end
      elsif body.respond_to?(:each)
        body.each do |s|
          s = s.to_s
          next if s.empty?
          write_all(sock, s)
          sent += s.bytesize
        end
      elsif body.respond_to?(:call)
        log("a streaming body is not taken; the answer has no body")
      end
      sent
    end

    def answer_error(sock, status, reason)
      text = "#{reason}\n"
      begin
        write_all(sock, "HTTP/1.1 #{status} #{reason}\r\ncontent-type: text/plain\r\n" \
                        "content-length: #{text.bytesize}\r\nconnection: close\r\n\r\n#{text}")
      rescue StandardError
        nil
      end
      log("#{status} #{reason}")
    end

    def write_all(sock, s)
      sock.write(s)
    end

    def close_quietly(sock)
      sock.close
    rescue StandardError
      nil
    end

    def log(line)
      @log.call(line) if @log
    end
  end

  # Where "\r\n\r\n" starts (in bytes), or nil
  def self.find_blank_line(buf)
    n = buf.bytesize
    i = 0
    while i + 3 < n
      if buf.getbyte(i) == 13 && buf.getbyte(i + 1) == 10 && buf.getbyte(i + 2) == 13 && buf.getbyte(i + 3) == 10
        return i
      end
      i += 1
    end
    nil
  end

  # An HTTP token: visible ASCII but no separators
  def self.token?(s)
    return false if s.nil? || s.empty?
    i = 0
    n = s.bytesize
    while i < n
      b = s.getbyte(i)
      return false if b <= 32 || b >= 127
      return false if b == 40 || b == 41 || b == 60 || b == 62 || b == 64 || b == 44 ||
                      b == 59 || b == 58 || b == 92 || b == 34 || b == 47 || b == 91 ||
                      b == 93 || b == 63 || b == 61 || b == 123 || b == 125
      i += 1
    end
    true
  end

  def self.digits?(s)
    return false if s.nil? || s.empty?
    i = 0
    n = s.bytesize
    while i < n
      b = s.getbyte(i)
      return false if b < 48 || b > 57
      i += 1
    end
    true
  end

  def self.pause_ms(ms)
    if Object.const_defined?(:Machine) && Machine.respond_to?(:delay_ms)
      Machine.delay_ms(ms)
    else
      sleep(ms / 1000.0)
    end
  end

  # Milliseconds from some fixed point
  def self.now_ms
    if Object.const_defined?(:Machine) && Machine.respond_to?(:board_millis)
      Machine.board_millis
    else
      (Time.now.to_f * 1000).to_i
    end
  end
end
