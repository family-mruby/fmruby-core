# The browser build's listening socket (doc/rack_server N11b): no TCP in a
# page, so a Web app's requests come from the page's Service Worker
# (src/page_server.c, wasm/web/sw.js and webapps.js) as the bytes of an
# HTTP/1.1 request, and HTTPServer reads and answers them as it does a
# TCPServer's connections:
#
#   HTTPServer.new(app, port: 8080, socket_class: FmrbRack::PageServer)
#
# The app is reached at <the page's folder>webapp/<port>/ of the same
# origin (url), and its SCRIPT_NAME is that path (script_name), so the
# links Rack and Sinatra make stay under it.
module FmrbRack
  # Whether this build has the page's server (the browser build)
  def self.page_server?
    respond_to?(:_page_listen)
  end

  class PageServer
    attr_reader :port

    def initialize(_host, port)
      @port = port.to_i
      # tells this app's hold on the port from an earlier one's
      @tag = rand(1 << 30) + 1
      raise "port #{@port} is in use by another app in this page" unless FmrbRack._page_listen(@port, @tag)
      @open = true
    end

    # The URL to open in a tab of this browser
    def url
      FmrbRack._page_url(@port)
    end

    def script_name
      @script_name ||= FmrbRack._page_url(@port, true)
    end

    # A request that has come, or nil
    def accept_nonblock
      return nil unless @open
      id = FmrbRack._page_accept(@port, @tag)
      if id < 0
        # another app took the port while this one did not ask (5 s)
        @open = false
        return nil
      end
      id == 0 ? nil : PageConnection.new(id)
    end

    def close
      FmrbRack._page_unlisten(@port, @tag) if @open
      @open = false
      nil
    end

    def closed?
      !@open
    end
  end

  # One request: its bytes come whole, the answer is written back and goes
  # to the page when the connection closes
  class PageConnection
    def initialize(id)
      @id = id
      @buf = nil
      @pos = 0
    end

    # Up to n bytes of the request; nil when there is no more (the request
    # is complete then: the page hands it over whole). Nothing is raised:
    # EOFError is the socket gem's, which this build does not have, and a
    # request the page dropped is let go as an idle one.
    def read_nonblock(n, *_rest)
      @buf ||= FmrbRack._page_read(@id) || ""
      size = @buf.bytesize
      return nil if @pos >= size
      out = @buf.byteslice(@pos, n)
      @pos += out.bytesize
      out
    end

    def write(s)
      n = FmrbRack._page_write(@id, s.to_s)
      raise IOError, "the page dropped the request" if n < 0
      n
    end

    def close
      FmrbRack._page_close(@id)
      nil
    end

    def remote_host
      "127.0.0.1"
    end
  end
end
