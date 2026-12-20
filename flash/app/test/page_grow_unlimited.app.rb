# unlimited_memory in .app.toml (doc/rack_server N11a): a copy of
# page_grow_limit.app.rb that keeps 512 KB strings, eight a frame, with no
# page limit. On the browser and the native builds the pool grows past the
# default six pages until the host's reserve (or the end of the page table)
# refuses the next page:
#   MEMPOOL: Pages: the host has .. KB to spare, 1 more pages would leave less than its reserve
# and the app ends its growth with NoMemoryError, logged here with how much
# it held; it lets go of what it held and goes on drawing. Elsewhere
# (the boards, the simulation) the setting is ignored and it stops at the
# default limit of six pages.

class PageGrowUnlimitedApp < FmrbApp
  BIG = 512 * 1024

  def on_create
    @kept = []
    @held = 0
    @step = 0
    @done = false
    Log.info("page_grow_unlimited: start")
  end

  def on_update
    unless @done
      begin
        8.times do
          @step += 1
          @kept << (("a".ord + (@step % 26)).chr * BIG)
          @held += BIG
        end
        Log.info("page_grow_unlimited: held #{@held / 1024} KB") if @step % 64 == 0
      rescue NoMemoryError
        @done = true
        @kept = []
        Log.info("page_grow_unlimited: NoMemoryError at #{@held / 1024} KB")
      end
    end
    clear_user_area
    @gfx.draw_text(8, 8, @done ? "stopped at #{@held / 1024} KB" : "held #{@held / 1024} KB", theme_fg)
    @gfx.present
    10
  end
end
