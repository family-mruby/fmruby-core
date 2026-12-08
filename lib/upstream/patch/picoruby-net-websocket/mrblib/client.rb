# Family mruby patch of picoruby-net-websocket/mrblib/client.rb.
#
# The handshake required both "101" and "Switching Protocols" somewhere in the
# response. RFC 6455 only requires status code 101; the reason phrase is the
# server's choice, and Chrome's DevTools endpoint answers
# "HTTP/1.1 101 WebSocket Protocol Handshake", which was rejected. Check that
# the status line starts with "HTTP/1.1 101" instead.
#
# The Host header now carries the port when it is not the scheme default
# (80 for ws, 443 for wss), as RFC 6455 / RFC 7230 ask.
#
# #receive polls a socket with nothing to read every 30 ms instead of 100 ms,
# which cut a request/response round trip (one send_text + receive) from
# about 100 ms to about 30 ms.
#
# On the Linux builds (the native program and the simulation,
# FmrbConst::PLATFORM == "linux") the poll interval also steps: 5 ms, then
# 10 ms, then 30 ms, and 100 ms once a wait has gone 1 s with nothing
# received. A wait starts at each #receive call and again after each frame
# that does not end it (ping/pong), and starts over at 5 ms. An answer that is
# already on its way is then seen within a few ms, while a long idle wait
# wakes up less often than the constant 30 ms did. The devices (ESP32) keep
# the constant 30 ms until the cost of shorter polls has been measured on
# them.
require 'socket'
require 'base64'
require 'random'
require 'pack'

module Net
  module WebSocket
    class Client
      attr_reader :url, :host, :port, :path
      attr_accessor :ssl_context

      def initialize(url)
        @url = url
        @headers = {}
        @fragments = []
        @use_ssl = false
        parse_url(url)
      end

      def self.connect(url, &block)
        client = new(url)
        client.connect
        if block
          begin
            block.call(client)
          ensure
            client.close
          end
        else
          client
        end
      end

      def add_header(name, value)
        @headers[name] = value
      end

      def connect
        begin
          # Wrap with SSL if using wss://
          if @use_ssl
            # Create default SSL context if not provided
            unless @ssl_context
              @ssl_context = SSLContext.new
              @ssl_context.verify_mode = SSLContext::VERIFY_PEER
            end

            # SSLSocket.open connects and performs the TLS handshake
            @socket = SSLSocket.open(@host, @port, @ssl_context)
          else
            @socket = TCPSocket.new(@host, @port)
          end
        rescue => e
          raise WebSocketError.new("Failed to connect to #{@host}:#{@port} - #{e.message}")
        end

        # Perform WebSocket handshake
        begin
          perform_handshake
        rescue => e
          @socket.close
          @socket = nil
          raise e
        end

        true
      end

      def connected?
        @socket ? !@socket.closed? : false
      end

      def send_text(text)
        send_frame(OPCODE_TEXT, text)
      end

      def send_binary(data)
        send_frame(OPCODE_BINARY, data)
      end

      def send(data, type: :text)
        opcode = type == :binary ? OPCODE_BINARY : OPCODE_TEXT
        send_frame(opcode, data)
      end

      def receive(timeout: nil)
        raise WebSocketError.new("Not connected") unless connected?

        deadline = timeout ? Time.now.to_f + timeout : nil
        stepped = (::FmrbConst::PLATFORM == "linux")
        polls = 0
        wait_start = Time.now.to_f

        while true
          if deadline && Time.now.to_f > deadline
            return nil
          end

          begin
            byte0 = @socket.read_nonblock(1)
          rescue EOFError
            raise ConnectionClosed.new("Connection closed by server")
          end
          if byte0
            opcode, payload = receive_frame(byte0)

            case opcode
            when OPCODE_TEXT, OPCODE_BINARY
              return payload
            when OPCODE_CLOSE
              # Server initiated close
              handle_close_frame(payload)
              raise ConnectionClosed.new("Connection closed by server")
            when OPCODE_PING
              # Respond with pong
              ping(payload)  # Echo ping payload in pong
            when OPCODE_PONG
              # Ignore pong (could store for latency measurement)
            end
            # A frame came in: the next wait starts at the short interval.
            polls = 0
            wait_start = Time.now.to_f
          else
            now = Time.now.to_f
            unless deadline && now >= deadline
              sleep_ms poll_interval_ms(stepped, polls, now - wait_start)
              polls += 1
            end
          end
        end
        return nil
      end

      def ping(payload = "")
        send_frame(OPCODE_PING, payload)
      end

      def close(code = CLOSE_NORMAL, reason = "")
        return unless connected?

        # Send close frame
        payload = [code].pack("n") + reason
        send_frame(OPCODE_CLOSE, payload)

        # Wait for close frame from server
        begin
          max_wait = 10  # Wait up to 1 second (10 * 100ms)
          while max_wait > 0 && !@socket.ready?
            sleep_ms 100
            max_wait -= 1
          end

          if @socket.ready?
            opcode, response = receive_frame
            if opcode == OPCODE_CLOSE
              # Close acknowledged
            end
          end
        rescue
          # Ignore errors during close
        end

        @socket.close
      end

      private

      # The sleep before the next look at the socket in #receive. Constant
      # 30 ms unless +stepped+ (Linux builds): 5, 10, then 30 ms, and 100 ms
      # after +waited+ seconds reach 1 with nothing received.
      def poll_interval_ms(stepped, polls, waited)
        return 30 unless stepped
        return 5 if polls == 0
        return 10 if polls == 1
        return 100 if waited >= 1.0
        30
      end

      def parse_url(url)
        # Simple URL parser for ws://host:port/path or wss://host:port/path
        if url.start_with?("wss://")
          @use_ssl = true
          url = url.byteslice(6..-1) || ""
          default_port = 443
        elsif url.start_with?("ws://")
          @use_ssl = false
          url = url.byteslice(5..-1) || ""
          default_port = 80
        else
          @use_ssl = false
          default_port = 80
        end

        if url.nil? || url.empty?
          raise ArgumentError.new("Invalid URL")
        end

        # Split host:port and path
        parts = url.split('/', 2)
        host_port = parts[0]
        @path = parts[1] ? "/" + parts[1] : "/"

        # Split host and port
        if host_port.include?(':')
          @host, port_str = host_port.split(':', 2)
          @port = port_str.to_i
        else
          @host = host_port
          @port = default_port
        end
      end

      def perform_handshake
        # Generate Sec-WebSocket-Key
        key_bytes = Random.urandom(16)
        # one line of RFC 4648 Base64 (RFC 6455), not encode64's MIME lines
        sec_key = Base64.strict_encode64(key_bytes)

        # Build HTTP request
        request = "GET #{@path} HTTP/1.1\r\n"
        default_port = @use_ssl ? 443 : 80
        if @port == default_port
          request << "Host: #{@host}\r\n"
        else
          request << "Host: #{@host}:#{@port}\r\n"
        end
        request << "Upgrade: websocket\r\n"
        request << "Connection: Upgrade\r\n"
        request << "Sec-WebSocket-Key: #{sec_key}\r\n"
        request << "Sec-WebSocket-Version: 13\r\n"

        # Add custom headers
        header_keys = @headers.keys
        hi = 0
        while hi < header_keys.size
          name = header_keys[hi]
          value = @headers[name]
          request << "#{name}: #{value}\r\n"
          hi += 1
        end

        request << "\r\n"

        # Send request
        @socket.write(request)

        # Read response
        response = read_http_response

        # Verify response
        # Only the status code matters (RFC 6455 4.1); the reason phrase varies.
        unless response.start_with?("HTTP/1.1 101")
          raise HandshakeError.new("Invalid handshake response")
        end

        # For simplicity, we don't verify Sec-WebSocket-Accept
        # In production, you should verify it using SHA-1 hash

        true
      end

      def read_http_response
        response = ""
        while true
          line = read_line
          response << line
          break if line == "\r\n"
        end
        response
      end

      def read_line
        line = ""
        begin
          while true
            char = @socket.readpartial(1)
            line << char
            break if line.end_with?("\r\n")
          end
        rescue EOFError
          raise ConnectionClosed.new("Connection closed during handshake")
        end
        line
      end

      def send_frame(opcode, payload)
        raise WebSocketError.new("Not connected") unless connected?

        # Build frame
        frame = ""

        # Byte 0: FIN + opcode
        fin = 0x80  # FIN bit set
        frame << [fin | opcode].pack("C")

        # Byte 1: MASK + payload length
        mask_bit = 0x80  # Client must mask
        length = payload.bytesize

        if length < 126
          frame << [mask_bit | length].pack("C")
        elsif length < 65536
          frame << [mask_bit | 126].pack("C")
          frame << [length].pack("n")
        else
          frame << [mask_bit | 127].pack("C")
          high = length >> 32
          low = length & 0xffffffff
          frame << [high, low].pack("NN")
        end

        # Masking key (4 random bytes)
        mask_key = Random.urandom(4)
        frame << mask_key

        # Masked payload
        masked_payload = mask_data(payload, mask_key)
        frame << masked_payload

        @socket.write(frame)
      end

      def receive_frame(first_byte = nil)
        while true
          # Read byte 0: FIN + opcode
          if first_byte
            byte0 = first_byte
            first_byte = nil
          else
            begin
              byte0 = @socket.readpartial(1)
            rescue EOFError
              raise ConnectionClosed.new("Connection closed")
            end
          end

          byte0_val = byte0.getbyte(0) || 0
          fin = (byte0_val & 0x80) != 0
          opcode = byte0_val & 0x0F

          # Read byte 1: MASK + payload length
          begin
            byte1 = @socket.readpartial(1)
          rescue EOFError
            raise ConnectionClosed.new("Connection closed")
          end

          byte1_val = byte1.getbyte(0) || 0
          masked = (byte1_val & 0x80) != 0
          payload_len = byte1_val & 0x7F

          # Read extended payload length
          if payload_len == 126
            len_bytes = @socket.read(2)
            if len_bytes.nil? || len_bytes.bytesize < 2
              raise ConnectionClosed.new("Incomplete frame")
            end
            payload_len = len_bytes.unpack("n")[0]
          elsif payload_len == 127
            len_bytes = @socket.read(8)
            if len_bytes.nil? || len_bytes.bytesize < 8
              raise ConnectionClosed.new("Incomplete frame")
            end
            high, low = len_bytes.unpack("NN")
            payload_len = ((high || 0) << 32) | (low || 0) # steep:ignore NoMethod
          end

          # Read masking key (if present)
          mask_key = nil
          if masked
            mask_key = @socket.read(4)
          end

          # Read payload
          payload = ""
          if payload_len > 0
            payload = @socket.read(payload_len)
            if payload.nil? || payload.bytesize < payload_len
              raise ConnectionClosed.new("Incomplete frame")
            end
          end

          # Unmask payload (if masked)
          if masked && mask_key
            payload = mask_data(payload, mask_key)
          end

          # Handle fragmentation
          if !fin
            # Fragmented message
            @fragments << {opcode: opcode, payload: payload}
            # Continue loop to read next fragment
          elsif opcode == OPCODE_CONTINUATION
            # Final fragment
            first_fragment = @fragments.shift
            unless first_fragment
              raise ProtocolError.new("Unexpected continuation frame")
            end
            opcode = first_fragment[:opcode]
            full_payload = first_fragment[:payload]

            fi = 0
            while fi < @fragments.length
              full_payload << @fragments[fi][:payload]
              fi += 1
            end
            full_payload << payload

            @fragments = []
            return [opcode, full_payload]
          else
            return [opcode, payload]
          end
        end
        # Should never reach here. Just for steep check
        raise ConnectionClosed.new("Connection closed. Should never reach here")
      end

      def mask_data(data, mask_key)
        result = ""
        i = 0
        len = data.bytesize
        while i < len
          byte = (data.getbyte(i) || 0)
          masked_byte = byte ^ (mask_key.getbyte(i % 4) || 0)
          result << [masked_byte].pack("C")
          i += 1
        end
        result
      end

      def handle_close_frame(payload)
        if payload.bytesize >= 2
          code = payload.byteslice(0, 2).unpack("n")[0] # steep:ignore
          reason = payload.bytesize > 2 ? (payload.byteslice(2..-1) || "") : ""
        else
          code = CLOSE_NORMAL
          reason = ""
        end
        send_frame(OPCODE_CLOSE, [code].pack("n") + reason) if connected?
        nil
      end
    end
  end
end
