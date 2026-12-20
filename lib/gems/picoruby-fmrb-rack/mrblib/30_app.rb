# The app a Web app runs as: an .app.toml with `rack = "config.ru"` (and no
# script beside it) is launched as this class (main/app/fmrb_app_task.c).
# It reads the config.ru named there, from the toml's folder (or serves a
# folder, when rack names one), listens on rack_port (8080 by default), and
# shows the URL and the requests in its Window. Closing it closes the socket.
module FmrbRack
  DEFAULT_PORT = 8080

  # Where the board's gems are (picoruby-fmrb-const; N3,
  # tools/fmrb_sd_gems.rb): one directory a gem, NAME-VERSION
  GEM_ROOTS = ["/mnt/sd/lib/ruby/gems", "/home/lib/ruby/gems"]

  # Whether the Web apps run the real rack: when the board has it
  def self.real_rack?
    GEM_ROOTS.any? do |top|
      ::File.directory?(top) && ::Dir.children(top).any? do |d|
        d.start_with?("rack-") && d.size > 5 && d.getbyte(5) >= 48 && d.getbyte(5) <= 57 &&
          ::File.file?("#{top}/#{d}/lib/rack.rb")
      end
    end
  end

  # The Rack app of a config.ru (or of a folder of files), with the working
  # directory set to its folder as rackup has it (Rack::Static's
  # root: "public" is beside config.ru). `require "rack"` is the real rack
  # when the board has it, else the small one (picoruby-fmrb-rack-lite).
  def self.load_app(path)
    if real_rack?
      # as `rackup -E none`, which this server is (no Lint, ShowExceptions
      # or CommonLogger put in front): Sinatra then is not in development,
      # whose host check would turn away the board's .local name
      ::ENV["RACK_ENV"] = "none" if ::Object.const_defined?(:ENV) && ::ENV["RACK_ENV"].nil?
      require "rack"
    else
      $LOADED_FEATURES << "rack" unless $LOADED_FEATURES.include?("rack")
    end
    if ::File.directory?(path)
      ::Dir.chdir(path)
      not_found = lambda { |env| [404, { "content-type" => "text/plain" }, ["not found\n"]] }
      return ::Rack::Static.new(not_found, urls: [""], root: path, index: "index.html")
    end
    ::Dir.chdir(::File.dirname(path))
    ::Rack::Builder.parse_file(path)
  end

  # The app class is made only when a Web app asks for it (the boot line is
  # `FmrbRack.server_app`): FmrbApp notes every subclass as the app to start,
  # so a class defined when the gem loads would be a second app class in any
  # VM that loads every gem (the checkpoint baseline does).
  def self.server_app
    return ServerApp if const_defined?(:ServerApp)
    klass = Class.new(::FmrbApp)
    klass.include(ServerAppMethods)
    const_set(:ServerApp, klass)
  end

  module ServerAppMethods
    LOG_ROWS = 8
    ROW_H = 10

    def on_create
      @rows = []
      @log_ids = []
      @shown_requests = -1
      @shown_kb = -1
      @http = nil
      w = @user_area_width - 8
      @ui = ::FmrbUI.new(self)
      @ui.label(:url, 4, 4, w, ROW_H, "")
      @ui.label(:url2, 4, 4 + ROW_H, w, ROW_H, "")
      @ui.label(:stat, 4, 4 + ROW_H * 2, w, ROW_H, "", color: theme_border)
      i = 0
      while i < LOG_ROWS
        id = "log#{i}".to_sym
        @log_ids << id
        @ui.label(id, 4, 8 + ROW_H * (3 + i), w, ROW_H, "")
        i += 1
      end
      clear_user_area
      start_server
      @ui.flush
    end

    def start_server
      toml = ::FmrbApp.script_path.to_s
      meta = ::FmrbApp.app_meta(toml) || {}
      @port = (meta["rack_port"] || DEFAULT_PORT.to_s).to_i
      target = meta["rack"] || "config.ru"
      path = target.start_with?("/") ? target : ::File.join(::File.dirname(toml), target)
      begin
        app = FmrbRack.load_app(path)
      rescue Exception => e
        failed("#{target}: #{e.class}: #{e.message}")
        return
      end
      @http = HTTPServer.new(app, port: @port, log: lambda { |line| add_log(line) })
      begin
        @http.start
      rescue Exception => e
        @http = nil
        failed("port #{@port}: #{e.message}")
        return
      end
      show_urls
      add_log("listening on #{@port}")
      show_stat
    end

    def show_urls
      info = ::FmrbApp.wifi_info
      ip = info ? info[:ip].to_s : ""
      name = info ? info[:hostname].to_s : ""
      ip = "localhost" if ip.empty? || ip == "0.0.0.0"
      @ui.set_text(:url, "http://#{ip}:#{@port}/")
      @ui.set_text(:url2, name.empty? ? "" : "http://#{name}.local:#{@port}/")
    end

    def failed(msg)
      ::Log.error("rack: #{msg}")
      @ui.set_text(:url, "Not serving")
      add_log(msg)
    end

    def add_log(line)
      ::Log.info("rack: #{line}")
      @rows << line.to_s
      @rows.shift while @rows.size > LOG_ROWS
      i = 0
      while i < LOG_ROWS
        @ui.set_text(@log_ids[i], @rows[i] || "")
        i += 1
      end
    end

    def show_stat
      return unless @http
      kb = ::FmrbApp.pool_used / 1024
      n = @http.requests
      return if n == @shown_requests && kb == @shown_kb
      @shown_requests = n
      @shown_kb = kb
      @ui.set_text(:stat, "#{n} requests, VM #{kb} KB")
    end

    def on_update
      return 200 unless @http
      busy = @http.poll
      show_stat
      @ui.flush
      busy ? 5 : 20
    end

    def on_event(ev)
      @ui.handle(ev)
      @ui.flush
    end

    def on_destroy
      @http.stop if @http
      @http = nil
    end
  end
end
