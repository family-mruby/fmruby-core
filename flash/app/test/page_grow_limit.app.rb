# The page limit of .app.toml max_pages (doc/vm_mem_pages P4): the same steps
# as page_grow.app.rb (a 32 KB string and 64 small ones kept per step, as much
# thrown away), but with no target the pool could reach, so it runs into its
# limit. Its .app.toml says max_pages = 3: the pool grows to three pages
#   MEMPOOL: Pool 5 grew by page 6 (holds 6,7,8, ...)
#   MEMPOOL: Pool 5: at its limit of 3 pages
# and the app ends with NoMemoryError, logged here with how much it held.

class PageGrowLimitApp < FmrbApp
  BIG = 32 * 1024

  def on_create
    @kept = []
    @small = []
    @held = 0
    @step = 0
    @done = false
    Log.info("page_grow_limit: start")
  end

  def on_update
    unless @done
      begin
        @step += 1
        @kept << (("a".ord + (@step % 26)).chr * BIG)
        junk = "z" * BIG
        64.times { |i| @small << "s#{@step}-#{i}" }
        @held += BIG
        if @step % 16 == 0
          Log.info("page_grow_limit: held #{@held / 1024} KB")
        end
      rescue NoMemoryError
        @done = true
        @kept = []
        @small = []
        Log.info("page_grow_limit: NoMemoryError at #{@held / 1024} KB")
      end
    end
    clear_user_area
    @gfx.draw_text(8, 8, @done ? "stopped at #{@held / 1024} KB" : "held #{@held / 1024} KB", theme_fg)
    @gfx.present
    50
  end
end
