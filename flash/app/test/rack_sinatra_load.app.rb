# How long `require "sinatra"` takes and how much of the VM it holds, with
# rack and Sinatra on the SD card (doc/rack_server N3, tools/fmrb_sd_gems.rb
# install). One line in the log: `sinatra_load: ...`. The pages the VM holds
# are in the MEMPOOL lines. It stops once it has written the line.
class RackSinatraLoadApp < FmrbApp
  def on_create
    @done = false
  end

  def on_update
    return 1000 if @done
    @done = true
    GC.start
    before = FmrbApp.pool_used
    t0 = Machine.board_millis
    begin
      require "sinatra"
      ok = "ok #{Sinatra::VERSION} rack #{Rack.release}"
    rescue Exception => e
      ok = "error #{e.class}: #{e.message} #{(e.backtrace || []).first(6).join(' | ')}"
    end
    t1 = Machine.board_millis
    after = FmrbApp.pool_used
    GC.start
    kept = FmrbApp.pool_used
    Log.info("sinatra_load: #{ok} ms=#{t1 - t0} used_before=#{before / 1024}KB used_after=#{after / 1024}KB " \
             "kept_after_gc=#{kept / 1024}KB features=#{$LOADED_FEATURES.size}")
    stop
    1000
  end
end
