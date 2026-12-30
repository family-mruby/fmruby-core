# Away - a running app goes to a machine in the cloud, goes on there with nobody
# watching, and comes back (doc/cloudflare/instruction_s2.md). The other side is
# edge/worker/src/guests.mjs.
#
#   Up, down: choose   Enter: leave it there, or bring it back
#   Delete: give up an app that ended there   R: ask again
#
# /home/away.toml names the machine:   url = "https://<host>/m/<name>"
#
# An app must never run in two places, and power may go at any time. So every
# step is written down in /home/away/<id>.state before it is taken, and what
# is not known is asked for, never assumed:
#
#   writing   the app was asked for its image; it still runs, or has closed
#   leaving   its image is here in /home/away; the machine there was asked to
#             start it, and it is not known whether it did
#   away      it is there; the image here is gone
#   taking    it was asked for, and it is not known whether it closed there
#   back      its image is here, and it runs nowhere
#   lost      the same, but it is the image it left with: it ended there
#   starting  it is being started here
#   telling   it runs here; the machine there still keeps the image

class AwayApp < FmrbApp
  DIR = "/home/away"
  CONF = "/home/away.toml"
  MAGIC = "FMRBAPP1"
  AGAIN_MS = 5000
  LINE_H = 13
  BUTTON_W = 40
  LABELS = { "away" => "Bring", "lost" => "Start", "back" => "Start" }

  class Stay
    attr_accessor :id, :state, :name, :note, :pid, :gen, :again_at, :asked

    def initialize(id, name)
      @id = id
      @name = name
      @note = ""
      @pid = -1
      @gen = 0
      @again_at = 0
    end
  end

  # ---- the app ----------------------------------------------------------------

  def on_create
    @hits = FmrbUI::HitAreas.new
    @stays = []
    @movable = {}
    @at = 0
    @message = ""
    read_conf
    Dir.mkdir(DIR) unless Dir.exist?(DIR)
    read_stays
    @ask_all = true
    look_here
    draw
  end

  def on_event(ev)
    if ev[:type] == :mouse_up
      row = @hits.id_at(ev[:x], ev[:y])
      return unless row
      @at = row
      act if ev[:x] >= @user_area_width - BUTTON_W - 4
    elsif ev[:type] == :key_down
      case ev[:scancode]
      when FmrbConst::KEY_UP then @at -= 1 if @at > 0
      when FmrbConst::KEY_DOWN then @at += 1 if @at < rows.size - 1
      when FmrbConst::KEY_ENTER, FmrbConst::KEY_KP_ENTER then act
      when FmrbConst::KEY_DELETE then give_up
      when FmrbConst::KEY_R then ask_again
      else return
      end
    else
      return
    end
    @changed = true
  end

  # One step at a time, each after the picture that announces it.
  def on_update
    look_here
    if @changed
      draw
      return 50
    end
    stay = @stays.find { |s| due?(s) }
    if stay
      step(stay)
      @changed = true
      return 50
    end
    if @ask_all
      @ask_all = false
      ask_all
      @changed = true
    end
    300
  end

  def on_control(msg)
    return unless msg["cmd"] == "checkpoint_result"
    stay = @stays.find { |s| s.state == "writing" && s.pid == msg["pid"] }
    return unless stay
    if msg["ok"]
      keep(stay, msg["path"].to_s)
    else
      say("#{stay.name} stays: #{msg["reason"]}")
      forget(stay)
    end
    @changed = true
  end

  # What is shown: the running apps, then those that are away.
  def rows
    @here + @stays
  end

  def act
    row = rows[@at]
    return unless row
    return leave(row) if row.is_a?(Hash)
    case row.state
    when "away" then put_state(row, "taking")
    when "lost", "back" then put_state(row, "back")
    else return
    end
    row.again_at = 0
    row.note = ""
  end

  def give_up
    row = rows[@at]
    return if !row || row.is_a?(Hash) || row.state != "lost"
    remove_images(row)
    put_state(row, "telling")
    row.note = "given up"
  end

  def ask_again
    @stays.each { |s| s.again_at = 0 }
    @ask_all = true
  end

  # ---- leaving ----------------------------------------------------------------

  def leave(app)
    return say("No machine in #{CONF}") unless @host
    return say("Wait: another app is on its way") if @stays.any? { |s| s.state == "writing" }
    stay = Stay.new(new_id, app[:name])
    stay.pid = app[:id]
    stay.gen = app[:gen]
    @stays << stay
    put_state(stay, "writing")
    why = FmrbApp.checkpoint(stay.pid)
    return say("#{stay.name} is asked for its image") unless why
    say("#{stay.name} stays: #{why}")
    forget(stay)
  end

  # Its image is under /tmp and it has closed.
  def keep(stay, path)
    copy(path, image(stay))
    copy(attributes(path), attributes(image(stay)))
    put_state(stay, "leaving")
    File.delete(path)
    File.delete(attributes(path))
    say("#{stay.name} is on its way")
  rescue => e
    say("#{stay.name} stays: #{e.message}")
    remove_images(stay)
    why = FmrbApp._checkpoint_restore(path)
    say("#{stay.name}: #{why}") if why
    forget(stay)
  end

  # ---- the steps ----------------------------------------------------------------

  def due?(stay)
    return false if ["away", "lost"].include?(stay.state)
    stay.again_at <= Machine.board_millis
  end

  def step(stay)
    case stay.state
    when "writing"  then find_written(stay)
    when "leaving"  then stay.asked ? settle(stay) : send_it(stay)
    when "taking"   then take(stay)
    when "back"     then start_here(stay)
    when "starting" then look_started(stay)
    when "telling"  then tell(stay)
    end
  end

  def send_it(stay)
    stay.asked = true
    parcel = pack(File.read(attributes(image(stay))), File.read(image(stay)))
    reply = call("PUT", "/#{stay.id}", parcel)
    arrived(stay, reply)
  end

  # Whether it got there is not known.
  def settle(stay)
    reply = call("GET", "/#{stay.id}")
    # The machine there promises not to start it any more, before it starts here.
    reply = call("POST", "/#{stay.id}/done") if reply && reply["state"] == "unknown"
    arrived(stay, reply)
  end

  def arrived(stay, reply)
    return later(stay) unless reply
    case reply["state"]
    when "here", "lost"
      put_state(stay, "away")
      remove_images(stay)
      stay.note = reply["reason"].to_s
      say("#{stay.name} is there")
    when "refused", "done"
      say("#{stay.name} stays: #{reply["reason"] || "it did not get there"}")
      put_state(stay, "back")
    else
      stay.note = reply["reason"].to_s
      later(stay)
    end
  end

  def take(stay)
    reply = call("POST", "/#{stay.id}/take")
    return later(stay) unless reply
    case reply["state"]
    when "taken", "lost"
      write(image(stay), reply["image"])
      write(attributes(image(stay)), reply["attributes"])
      stay.note = reply["reason"].to_s
      put_state(stay, reply["state"] == "taken" ? "back" : "lost")
      say(reply["state"] == "taken" ? "#{stay.name} is back" : "#{stay.name} ended there")
    when "here"
      stay.note = reply["reason"].to_s
      put_state(stay, "away")
      say("#{stay.name} stays there: #{stay.note}")
    else
      say("#{stay.name} is not known there")
      forget(stay)
    end
  end

  def start_here(stay)
    # Gone after a restart of this machine, as the app is (see look_started).
    write(mark(stay), "")
    put_state(stay, "starting")
    @starting = FmrbApp._checkpoint_restore(image(stay)) ? nil : stay
    return if @starting
    put_state(stay, "lost")
    stay.note = "it could not be started"
  end

  def look_started(stay)
    if @starting == stay
      status, _pid, what = FmrbApp._checkpoint_restore_poll
      return if status == "pending"
      @starting = nil
      if status != "restored"
        stay.note = what
        put_state(stay, "lost")
        return say("#{stay.name} could not start: #{what}")
      end
    elsif !(File.exist?(mark(stay)) && FmrbApp.ps.any? { |p| p[:name] == stay.name })
      return put_state(stay, "back")       # this app or this machine ended before it was up
    end
    put_state(stay, "telling")
    remove_images(stay)
    @movable[stay.name] = true
  end

  def tell(stay)
    reply = call("POST", "/#{stay.id}/done")
    return forget(stay) if reply && reply["state"] == "done"
    later(stay)
  end

  # This app ended while the other wrote its image.
  def find_written(stay)
    if FmrbApp.ps.any? { |p| p[:id] == stay.pid && p[:gen] == stay.gen }
      # The answer comes to on_control, if it was this run that asked.
      return stay.again_at = Machine.board_millis + 200 unless stay.asked
      return forget(stay)
    end
    return stay.again_at = Machine.board_millis + 200 unless stay.asked
    Dir.children("/tmp").each do |name|
      next unless name.end_with?(".ckpt")
      path = "/tmp/#{name}"
      next unless File.read(attributes(path)).include?("app_screen_name = \"#{stay.name}\"\n")
      return keep(stay, path)
    end
    say("#{stay.name} ended")
    forget(stay)
  end

  def later(stay)
    stay.note = "cannot be confirmed" if stay.note.empty?
    stay.again_at = Machine.board_millis + AGAIN_MS
    say("No answer from the machine there")
  end

  # How those are that are there.
  def ask_all
    away = @stays.select { |s| s.state == "away" }
    return if away.empty?
    reply = call("GET", "")
    away.each do |stay|
      guest = reply && reply["guests"].find { |g| g["id"] == stay.id }
      stay.note = if !reply then "cannot be confirmed"
                  elsif !guest then "not known there"
                  else guest["reason"].to_s
                  end
    end
  end

  # ---- the machine there ----------------------------------------------------------

  def read_conf
    conf = File.exist?(CONF) ? FmrbToml.load(CONF) : nil
    url = URI.parse(conf["url"].to_s) if conf && conf["url"]
    return unless url && url.host
    @host = url.host
    @port = url.port
    @ssl = url.scheme == "https"
    @path = url.path
  end

  # The reply as a Hash with "state" (or "guests"); a parcel has "attributes"
  # and "image" too. nil: none, or one that says nothing.
  def call(method, path, body = nil)
    http = Net::HTTP.new(@host, @port)
    http.use_ssl = true if @ssl
    request = Net::HTTPGenericRequest.new(method, "#{@path}/guests#{path}", { "x-fmrb-guest" => "1" })
    request.body = body || (method == "POST" ? "" : nil)
    response = nil
    http.start { |h| response = h.request(request) }
    text = response.body.to_s
    reply = text.start_with?(MAGIC) ? unpack(text) : JSON.parse(text)
    reply.is_a?(Hash) && (reply["state"] || reply["guests"]) ? reply : nil
  rescue => e
    Log.warn("away: #{method} #{path}: #{e.class} #{e.message}")
    nil
  end

  # As in guests.mjs: the magic, three lengths, three parts and a ".".
  def pack(attributes, image)
    [MAGIC, [0, attributes.bytesize, image.bytesize].pack("VVV"), attributes, image, "."].join
  end

  def unpack(parcel)
    return nil if parcel.bytesize < 21
    sizes = parcel.byteslice(8, 12).unpack("VVV")
    return nil if parcel.bytesize != 21 + sizes[0] + sizes[1] + sizes[2]
    return nil if parcel.getbyte(-1) != 0x2E
    reply = JSON.parse(parcel.byteslice(20, sizes[0]))
    reply["attributes"] = parcel.byteslice(20 + sizes[0], sizes[1])
    reply["image"] = parcel.byteslice(20 + sizes[0] + sizes[1], sizes[2])
    reply
  end

  # ---- the files ------------------------------------------------------------------

  def image(stay)
    "#{DIR}/#{stay.id}.ckpt"
  end

  def attributes(path)
    path.sub(".ckpt", ".toml")
  end

  def mark(stay)
    "/tmp/away_#{stay.id}"
  end

  # In one step: the old one or the new one is there.
  def put_state(stay, state)
    stay.state = state
    path = "#{DIR}/#{stay.id}"
    write("#{path}.new", "#{state}\n#{stay.name}\n#{stay.pid}\n#{stay.gen}\n")
    File.rename("#{path}.new", "#{path}.state")
    Log.info("away: #{stay.name} #{stay.id} #{state}")
  end

  def read_stays
    Dir.children(DIR).sort.each do |file|
      next unless file.end_with?(".state")
      state, name, pid, gen = File.read("#{DIR}/#{file}").split("\n")
      stay = Stay.new(file.sub(".state", ""), name)
      stay.state = state
      stay.pid = pid.to_i
      stay.gen = gen.to_i
      # What an earlier run of this app asked for has no answer any more.
      stay.asked = true
      @stays << stay
    end
  end

  def forget(stay)
    remove_images(stay)
    File.delete("#{DIR}/#{stay.id}.state")
    File.delete(mark(stay)) if File.exist?(mark(stay))
    @stays.delete(stay)
  end

  def remove_images(stay)
    [image(stay), attributes(image(stay))].each { |path| File.delete(path) if File.exist?(path) }
  end

  def copy(from, to)
    write(to, File.read(from))
    raise "no room" if File.size(to) != File.size(from)
  end

  def write(path, data)
    File.open(path, "w") { |f| f.write(data) }
  end

  def new_id
    format("%08x%04x%04x", Time.now.to_i, Machine.board_millis & 0xFFFF, Random.rand(0x10000))
  end

  # ---- the picture ------------------------------------------------------------------

  # The apps that run here and can go.
  def look_here
    here = FmrbApp.ps.select do |p|
      p[:type] == 2 && p[:vm_type] == 0 && p[:id] != FmrbApp.pid && movable?(p[:name]) &&
        @stays.none? { |s| s.pid == p[:id] && s.gen == p[:gen] && s.state == "writing" }
    end
    return if @here && here.map { |p| [p[:id], p[:gen]] } == @here.map { |p| [p[:id], p[:gen]] }
    @here = here
    @changed = true
  end

  # The list of processes does not say it, but the files of the apps do. Read
  # again for a name that is new; one that is in none (a built-in app, one of
  # another folder) is not shown.
  def movable?(name)
    unless @movable.key?(name)
      ["/app", "/home"].each do |dir|
        each_app(dir, 3) do |path|
          meta = FmrbApp.app_meta(path)
          next unless meta && meta["app_screen_name"]
          @movable[meta["app_screen_name"]] = ["1", "true"].include?(meta["movable"].to_s)
        end
      end
      @movable[name] = false unless @movable.key?(name)
    end
    @movable[name]
  end

  def each_app(dir, depth, &block)
    Dir.children(dir).each do |name|
      path = "#{dir}/#{name}"
      if name.end_with?(".app.rb") then block.call(path)
      elsif depth > 0 && File.directory?(path) then each_app(path, depth - 1, &block)
      end
    end
  end

  def say(text)
    @message = text
    Log.info("away: #{text}")
  end

  def draw
    @changed = false
    clear_user_area
    @hits.clear
    @at = rows.size - 1 if @at >= rows.size
    @at = 0 if @at < 0
    @y = 4
    title("Running here")
    @here.each_with_index { |p, i| line(i, p[:name], "", "Leave") }
    title(@host ? "At #{@host}#{@path}" : "No machine: write url = \"...\" to #{CONF}")
    @stays.each_with_index do |s, i|
      line(@here.size + i, s.name, "#{s.state}#{s.note.empty? ? "" : ": "}#{s.note}", LABELS[s.state])
    end
    @gfx.draw_text(4, @user_area_height - 11, @gfx.fit_text(@message, @user_area_width - 8, ".."), theme_accent)
    @gfx.present
  end

  def title(text)
    @y += 3
    @gfx.draw_text(4, @y, @gfx.fit_text(text, @user_area_width - 8, ".."), theme_accent)
    @y += LINE_H - 2
  end

  def line(row, name, state, button)
    width = @user_area_width - 8
    @gfx.draw_rect(2, @y - 1, width + 4, LINE_H, theme_accent) if row == @at
    @gfx.draw_text(6, @y + 2, @gfx.fit_text(state.empty? ? name : "#{name} - #{state}", width - BUTTON_W - 8, ".."), theme_fg)
    if button
      x = width - BUTTON_W + 4
      @gfx.fill_rect(x, @y, BUTTON_W, LINE_H - 2, FmrbConst::THEME_BUTTON)
      @gfx.draw_text(x + 4, @y + 2, button, theme_fg_light)
    end
    @hits.add(row, 0, @y, @user_area_width, LINE_H)
    @y += LINE_H
  end
end
