# How long `require "sinatra/base"` takes, how many File.file? it asks (and how many of
# them on the SD card) and
# how much of the VM it holds, with rack and Sinatra on the SD card
# (doc/rack_server N3 and N5, tools/fmrb_sd_gems.rb install). One line in
# the log: `sinatra_load: ...`. $LOADED_FEATURES after the require, one a
# line, goes to /home/sinatra_load_features.txt (to compare two builds). The
# pages the VM holds are in the MEMPOOL lines. It stops once it has written
# the line.
class << File
  alias_method :__probe_file?, :file?
  def file?(path)
    $__probe_file_q += 1
    $__probe_file_sd += 1 if path.to_s.start_with?("/mnt/sd/")
    __probe_file?(path)
  end
end
$__probe_file_q = 0
$__probe_file_sd = 0

class RackSinatraLoadApp < FmrbApp
  def on_create
    @done = false
  end

  def on_update
    return 1000 if @done
    @done = true
    GC.start
    before = FmrbApp.pool_used
    $__probe_file_q = 0
    $__probe_file_sd = 0
    t0 = Machine.board_millis
    begin
      require "sinatra/base"
      ok = "ok #{Sinatra::VERSION} rack #{Rack.release}"
    rescue Exception => e
      ok = "error #{e.class}: #{e.message} #{(e.backtrace || []).first(6).join(' | ')}"
    end
    t1 = Machine.board_millis
    asked = "#{$__probe_file_q} (sd #{$__probe_file_sd})"
    after = FmrbApp.pool_used
    GC.start
    kept = FmrbApp.pool_used
    File.open("/home/sinatra_load_features.txt", "w") { |f| f.write($LOADED_FEATURES.join("\n") + "\n") }
    Log.info("sinatra_load: #{ok} ms=#{t1 - t0} file_q=#{asked} used_before=#{before / 1024}KB " \
             "used_after=#{after / 1024}KB kept_after_gc=#{kept / 1024}KB features=#{$LOADED_FEATURES.size}")
    stop
    1000
  end
end
