# Family mruby patch of picoruby-net-http/mrblib/http_client.rb.
# Upstream only accepts URL Strings in Net::HTTP.get / get_response /
# post_form; passing a URI object (the canonical CRuby style,
# Net::HTTP.get_response(URI.parse(...))) fell into the plain-host branch
# and tried to connect to the URI object itself on port 80. Accept URI
# objects via duck typing (respond_to?(:host)) in the three class methods.
#
# read_response read the headers and the chunks with @socket.read(8192).
# BasicSocket#read(n) does not return until n bytes have arrived or the peer
# closes, so a response shorter than 8192 bytes from a server that keeps the
# connection open (Chrome's DevTools /json/list ignores "Connection: close")
# sat in the buffer until the read timeout. Those two loops now use
# readpartial(8192), which returns whatever has arrived (EOF is mapped back to
# nil so the loops end as before). The Content-Length read(remaining) and the
# read-until-close branch are left as they were: there, waiting is correct.
#
# get_pieces hands the body on as it arrives instead of building it up: the
# whole-response path holds several copies of the body at once.
require 'socket'
require 'uri'

module Net
  # --------------------------------------------------------------------------
  # HTTP - Main HTTP client class
  # --------------------------------------------------------------------------
  class HTTP
    attr_accessor :address, :port, :open_timeout, :read_timeout
    attr_accessor :use_ssl, :verify_mode, :ca_file, :ca_path
    attr_reader :started

    # Create new HTTP client
    def initialize(address, port = nil)
      @address = address
      @port = port || 80
      @socket = nil
      @started = false
      @use_ssl = false
      @verify_mode = nil
      @ca_file = nil
      @ca_path = nil
      @open_timeout = 60
      @read_timeout = 60
    end

    # Start HTTP session
    def start
      raise IOError, "HTTP session already started" if @started

      # Create socket connection
      begin
        # Wrap with SSLSocket if SSL is enabled
        if @use_ssl
          # Create SSL context
          ssl_ctx = SSLContext.new

          # Set CA file if provided
          if @ca_file
            ssl_ctx.ca_file = @ca_file # steep:ignore
          end

          # Set verify mode (default to VERIFY_PEER if not specified)
          ssl_ctx.verify_mode = @verify_mode || SSLContext::VERIFY_PEER

          # Connect directly with hostname and port
          # (avoids unnecessary plain TCP connection on platforms like RP2040
          # where SSLSocket creates its own TLS+TCP connection internally)
          @socket = SSLSocket.open(@address, @port, ssl_ctx)
        else
          @socket = TCPSocket.new(@address, @port)
        end
      rescue => e
        raise IOError, "Failed to connect to #{@address}:#{@port} - #{e.message}"
      end

      @started = true

      # If block given, yield self and ensure finish
      if block_given?
        begin
          yield self
        ensure
          finish
        end
      end

      self
    end

    # Finish HTTP session
    def finish
      # Always close: SSLSocket#closed? also reports true after a peer EOF
      # while the native TLS session is still allocated, so guarding on it
      # leaked the session. #close on an already-released socket raises,
      # which is safe to ignore here.
      if @socket
        begin
          @socket.close
        rescue
          # already released
        end
      end
      @socket = nil
      @started = false
    end

    # Check if session is active
    def active?
      @started && @socket && !@socket.closed?
    end

    # Send GET request
    if RUBY_ENGINE == 'mruby'
      def get(path, initheader = nil, dest = nil, &block)
        request(Get.new(path, initheader), &block)
      end
    else # mruby/c
      def get(path, initheader = nil, dest = nil, &block)
        if self.class? # picoruby-metaprog
          # @type var initheader: String
          res = Net::HTTP._get(path, initheader, dest)
          # @type var res: Net::HTTPResponse
          return res # Truth: It's a String
        end
        request(Get.new(path, initheader), &block)
      end
    end

    # Send HEAD request
    def head(path, initheader = nil)
      request(Head.new(path, initheader))
    end

    # Send POST request
    def post(path, data, initheader = nil, dest = nil, &block)
      req = Post.new(path, initheader)
      req.body = data
      request(req, &block)
    end

    # Send PUT request
    def put(path, data, initheader = nil, dest = nil, &block)
      req = Put.new(path, initheader)
      req.body = data
      request(req, &block)
    end

    # Send DELETE request
    def delete(path, initheader = nil, dest = nil, &block)
      request(Delete.new(path, initheader), &block)
    end

    # Send generic HTTP request
    def request(req, body = nil, &block)
      start unless @started
      raise ArgumentError, "Request must be an HTTPRequest" unless req.is_a?(HTTPGenericRequest)

      # Set body if provided
      req.body = body if body

      # Set default headers
      req.set_default_headers(@address, @port)

      # Send request
      request_string = req.to_s
      @socket.write(request_string)

      # Read response
      response_string = read_response

      # Parse response
      response = HTTPResponse.parse(response_string)

      # Call block with response body if given
      if block && response.body
        yield response.body
      end

      response
    end

    # Class method: Simple GET request
    # Note: Renamed from 'get' to avoid mruby/c limitation where class methods
    # and instance methods cannot have the same name
    def self._get(host, path = nil, port = nil)
      if host.respond_to?(:host)
        # URI object (CRuby style: Net::HTTP.get(URI.parse(...)))
        uri = host
        host = uri.host
        path ||= uri.request_uri
        port ||= uri.port
        use_ssl = uri.scheme == 'https'
      elsif host.start_with?('http')
        # Parse URI
        uri = URI.parse(host)
        raise ArgumentError, "not an http or https URI: #{host}" unless uri.is_a?(URI::HTTP)
        host = uri.host
        path ||= uri.request_uri
        port ||= uri.port
        use_ssl = uri.scheme == 'https'
      else
        port ||= 80
        use_ssl = false
      end
      if path.nil?
        raise ArgumentError, "Path cannot be nil"
      end

      http = new(host, port)
      http.use_ssl = use_ssl if use_ssl
      body = nil
      http.start do |h|
        response = h.get(path)
        body = response.body
      end
      body
    end

    if RUBY_ENGINE == 'mruby'
      class << self
        alias get _get
      end
    end

    # Class method: Get response object
    # Note: Safe from mruby/c limitation as no instance method with same name exists
    def self.get_response(uri_or_host, path = nil, port = nil)
      if uri_or_host.respond_to?(:host)
        # URI object (CRuby style: Net::HTTP.get_response(URI.parse(...)))
        uri = uri_or_host
        host = uri.host
        path ||= uri.request_uri
        port ||= uri.port
        use_ssl = uri.scheme == 'https'
      elsif uri_or_host.is_a?(String) && uri_or_host.start_with?('http')
        # Parse URI
        uri = URI.parse(uri_or_host)
        raise ArgumentError, "not an http or https URI: #{uri_or_host}" unless uri.is_a?(URI::HTTP)
        host = uri.host
        path = uri.request_uri
        port = uri.port
        use_ssl = uri.scheme == 'https'
      else
        host = uri_or_host
        path ||= '/'
        port ||= 80
        use_ssl = false
      end

      http = new(host, port)
      http.use_ssl = use_ssl if use_ssl
      # HTTP#start returns self, not the block value; capture the response
      res = nil
      http.start do |h|
        res = h.get(path)
      end
      res
    end

    # GET uri (a URI object) with the body of a 2xx answer given to sink in
    # pieces of at most PIECE bytes as they arrive; the response returned has
    # no body. A piece is emptied when sink returns, and sink answering false
    # ends the fetch there. Raises HTTPBadResponse when the connection closes
    # before the body's end.
    def self.get_pieces(uri, sink)
      http = new(uri.host, uri.port)
      http.use_ssl = true if uri.scheme == 'https'
      res = nil
      http.start do |h|
        res = h.request_pieces(Get.new(uri.request_uri), sink)
      end
      res
    end

    # Class method: POST form data
    # Note: Safe from mruby/c limitation as no instance method with same name exists
    def self.post_form(url, params)
      uri = url.respond_to?(:host) ? url : URI.parse(url)
      raise ArgumentError, "not an http or https URI: #{url}" unless uri.is_a?(URI::HTTP)
      req = Post.new(uri.request_uri)
      req['content-type'] = 'application/x-www-form-urlencoded'
      req.body = URI.encode_www_form(params)

      http = new(uri.host, uri.port)
      http.use_ssl = (uri.scheme == 'https')
      # HTTP#start returns self, not the block value; capture the response
      res = nil
      http.start do |h|
        res = h.request(req)
      end
      res
    end

    PIECE = 4096

    # get_pieces on a started session
    def request_pieces(req, sink)
      req.set_default_headers(@address, @port)
      @socket.write(req.to_s)

      head = ""
      head_end = nil
      until head_end
        part = read_piece(PIECE)
        raise HTTPBadResponse, "Incomplete HTTP headers" if part.nil? || head.bytesize > 16384
        head += part
        head_end = head.byteindex("\r\n\r\n")
      end
      rest = head.byteslice(head_end + 4, head.bytesize - head_end - 4).to_s
      res = HTTPResponse.parse(head.byteslice(0, head_end + 2).to_s)
      code = res.code.to_i
      return res if code < 200 || code >= 300 || code == 204

      if res['transfer-encoding'].to_s.downcase.include?('chunked')
        sink_chunks(rest, sink)
      else
        length = res['content-length']
        sink_plain(rest, length ? length.to_i : nil, sink)
      end
      res
    end

    # At most max bytes that have arrived, or nil at the end
    def read_piece(max)
      part = @socket.readpartial(max)
      part.nil? || part.empty? ? nil : part
    rescue EOFError
      nil
    end

    # part to sink, then let its buffer go at once: the collector counts
    # objects, not bytes, so pieces left to it would pile up. false to stop.
    def sink_part(part, sink)
      go = part.empty? ? true : sink.call(part)
      part.replace("")
      go != false
    end

    # A body of length bytes (nil: up to the close), its first bytes in part
    def sink_plain(part, length, sink)
      left = length
      while true
        if part
          left -= part.bytesize if left
          return unless sink_part(part, sink)
        end
        return if left && left <= 0
        part = read_piece(left && left < PIECE ? left : PIECE)
        next if part
        raise HTTPBadResponse, "the connection closed #{left} bytes early" if left
        return
      end
    end

    # A chunked body; buf holds what has arrived of it
    def sink_chunks(buf, sink)
      left = 0        # bytes of the current chunk still to come
      crlf = false    # the CRLF after a chunk's data is still to come
      while true
        if left > 0 && !buf.empty?
          n = buf.bytesize < left ? buf.bytesize : left
          part = buf.byteslice(0, n).to_s
          buf = rest_of(buf, n)
          left -= n
          crlf = left == 0
          return unless sink_part(part, sink)
          next
        end
        if left == 0
          if crlf && buf.bytesize >= 2
            buf = rest_of(buf, 2)
            crlf = false
          end
          e = crlf ? nil : buf.byteindex("\r\n")
          if e
            left = hex_to_i(buf.byteslice(0, e).to_s)
            return if left <= 0
            buf = rest_of(buf, e + 2)
            next
          end
          raise HTTPBadResponse, "Invalid chunk size" if buf.bytesize > 1024
        end
        part = read_piece(PIECE)
        raise HTTPBadResponse, "the connection closed early" unless part
        if buf.empty?
          buf = part
        else
          both = buf + part
          buf.replace("")
          part.replace("")
          buf = both
        end
      end
    end

    # buf from byte n on; buf itself lets go of its buffer
    def rest_of(buf, n)
      rest = buf.byteslice(n, buf.bytesize - n).to_s
      buf.replace("")
      rest
    end

    private

    # Read full HTTP response from socket
    def read_response
      response = ""
      headers_done = false
      content_length = nil
      chunked = false

      # Read status line and headers
      while true
        line = read_some
        break unless line

        response += line

        # Check if we have complete headers
        if response.include?("\r\n\r\n")
          headers_done = true
          break
        end
      end

      unless headers_done
        raise HTTPBadResponse, "Incomplete HTTP headers"
      end

      # Parse headers to determine body reading strategy
      header_end = response.index("\r\n\r\n") || 0
      headers_part = response[0..header_end + 3] || ''

      # Check for Content-Length (case-insensitive search)
      headers_lower = headers_part.downcase
      cl_idx = headers_lower.index('content-length:')
      if cl_idx
        # Extract the value after "content-length:"
        start_idx = cl_idx + 15  # length of "content-length:"
        line_end = headers_part.index("\r\n", start_idx)
        if line_end
          value_str = headers_part[start_idx..(line_end - 1)]&.strip || ''
          # Parse integer from string
          content_length = 0
          value_str.each_char do |c|
            if c >= '0' && c <= '9'
              content_length = content_length * 10 + (c.ord - '0'.ord)
            else
              break if content_length > 0  # Stop at first non-digit after digits
            end
          end
        end
      end

      # Check for Transfer-Encoding: chunked (case-insensitive)
      if headers_lower.index('transfer-encoding:') &&
         headers_lower.index('chunked')
        chunked = true
      end

      # Read body based on headers
      if content_length
        # Read exact content length (may span several reads).
        #
        # Count BYTES, not characters. Content-Length is a byte count, while
        # String#length is a character count -- for a body with any multi-byte
        # UTF-8 in it the two disagree, `remaining` never reaches zero, and the
        # client reads again from a socket that has nothing left to give. That
        # surfaces as "SSL read failed" and it depends on the content, so the
        # same code fetches an ASCII page happily and dies on a Japanese one.
        # (Measured 2026-09-02 against raw.githubusercontent.com: the LICENSE
        # came back fine, a .app.toml with a Japanese description did not.)
        remaining = content_length - (response.bytesize - header_end - 4)
        while remaining > 0
          body_part = @socket.read(remaining)
          break unless body_part
          response += body_part
          remaining -= body_part.bytesize
        end
      elsif chunked
        # Read until the terminating zero-length chunk, then de-frame.
        # (Guard against re-reading when the whole body already arrived with
        # the headers: reading again would block until the socket timeout.)
        until response.end_with?("0\r\n\r\n")
          chunk = read_some
          break unless chunk
          response += chunk
        end
        headers_part = response[0..header_end + 3] || ''
        raw = response[header_end + 4, response.length] || ''
        response = headers_part + dechunk(raw)
      else
        # Read until connection closes
        while true
          chunk = @socket.read(8192)
          break unless chunk
          response += chunk
        end
      end

      response
    end

    # Return what has arrived (up to 8192 bytes) without waiting for more;
    # nil at EOF, like BasicSocket#read.
    def read_some
      begin
        @socket.readpartial(8192)
      rescue EOFError
        nil
      end
    end

    # Decode HTTP/1.1 chunked transfer-encoding into the raw body.
    # Each chunk is "<hex-size>[;ext]\r\n<data>\r\n"; a zero size ends it.
    def dechunk(raw)
      decoded = ""
      pos = 0
      len = raw.length
      while pos < len
        crlf = raw.index("\r\n", pos)
        break unless crlf
        size = hex_to_i(raw[pos...crlf])
        break if size <= 0
        data_start = crlf + 2
        break if data_start + size > len
        decoded += raw[data_start, size]
        pos = data_start + size + 2  # skip the data and its trailing CRLF
      end
      decoded
    end

    # Parse a hex string up to the first non-hex character (chunk-size line
    # may carry ";extensions"). String#to_i(16) is avoided for portability.
    def hex_to_i(str)
      v = 0
      i = 0
      while i < str.length
        c = str[i]
        if c >= '0' && c <= '9'
          v = v * 16 + (c.ord - '0'.ord)
        elsif c >= 'a' && c <= 'f'
          v = v * 16 + (c.ord - 'a'.ord + 10)
        elsif c >= 'A' && c <= 'F'
          v = v * 16 + (c.ord - 'A'.ord + 10)
        else
          break
        end
        i += 1
      end
      v
    end

    # Check if using SSL
    def use_ssl?
      @use_ssl
    end
  end
end
