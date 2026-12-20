# Writes to a TCP socket whose other end has gone (doc/rack_server N9c).
# On the sim and the native build a send to such a socket used to raise
# SIGPIPE and end the whole core process; now the write fails with a Ruby
# exception. Both ends are in this app over 127.0.0.1: the server side
# writes after the client closed, then the client writes after the server
# side closed. With /home/epipe_probe_tls.txt ("host port" of a TLS server
# that closes each connection at once), a TLS socket writes after that
# close too (certificates not checked). Each case logs one line beginning
# `epipe_probe:`, and `epipe_probe: alive` at the end says the process
# lived through it. The TCP cases run twice: before the VM has the Errno
# classes (RuntimeError), and after naming CRubyCompat, which makes them
# (Errno::EPIPE, as CRuby raises; doc/rack_server N10). The TLS case runs
# after that.
class SocketEpipeProbeApp < FmrbApp
  PORT = 18_181
  TLS_FILE = "/home/epipe_probe_tls.txt"

  def on_create
    Log.info("epipe_probe: start")
    run_case("server writes after the client closed", PORT, :server)
    run_case("client writes after the server closed", PORT + 1, :client)
    CRubyCompat
    run_case("with Errno: server writes after the client closed", PORT + 2, :server)
    run_case("with Errno: client writes after the server closed", PORT + 3, :client)
    tls_case if File.exist?(TLS_FILE)
    Log.info("epipe_probe: alive")
  end

  def tls_case
    host, port = File.open(TLS_FILE, "r") { |f| f.read }.split
    ctx = SSLContext.new
    ctx.verify_mode = SSLContext::VERIFY_NONE
    tcp = TCPSocket.new(host, port.to_i)
    ssl = SSLSocket.new(tcp, ctx)
    ssl.connect
    Machine.delay_ms(200)
    write_until_error("TLS writes after the server closed", ssl)
    [ssl, tcp].each { |s| s.close rescue nil }
  rescue => e
    Log.info("epipe_probe: TLS setup: #{e.class}: #{e.message}")
  end

  def write_until_error(name, w)
    chunk = "x" * 1024
    n = 0
    begin
      while n < 100
        w.write(chunk)
        n += 1
        Machine.delay_ms(5)
      end
      Log.info("epipe_probe: #{name}: no error after #{n} writes")
    rescue => e
      Log.info("epipe_probe: #{name}: #{e.class}: #{e.message} after #{n} writes")
    end
  end

  def run_case(name, port, writer)
    server = TCPServer.new("127.0.0.1", port)
    cli = TCPSocket.new("127.0.0.1", port)
    srv = server.accept
    if writer == :server
      cli.close
      w = srv
    else
      srv.close
      w = cli
    end
    Machine.delay_ms(50)
    write_until_error(name, w)
    [w, srv, cli, server].each { |s| s.close rescue nil }
  end
end
