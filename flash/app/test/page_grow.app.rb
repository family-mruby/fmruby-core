# Holds more than one page of its VM pool (doc/vm_mem_pages P2): every step
# keeps a 32 KB string and 64 small ones and throws as much away, until it
# holds TARGET_KB. On a build with paged app pools (Modern, the simulation)
# the pool grows by a page each time the collector cannot make room, and the
# log shows it:
#   MEMPOOL: Pool 5 grew by page 7 (holds 8,7, ...)
# Killing the app gives every page back:
#   MEMPOOL: Pool 5 gave back pages 8,7,...
# Where pools do not grow (Retro), it ends with NoMemoryError at one pool.

class PageGrowApp < FmrbApp
  TARGET_KB = 4096
  BIG = 32 * 1024

  def on_create
    @kept = []
    @small = []
    @held = 0
    @step = 0
    Log.info("page_grow: start, target #{TARGET_KB} KB")
  end

  def on_update
    if @held < TARGET_KB * 1024
      @step += 1
      @kept << (("a".ord + (@step % 26)).chr * BIG)
      junk = "z" * BIG
      64.times { |i| @small << "s#{@step}-#{i}" }
      @held += BIG
      if @step % 16 == 0 || @held >= TARGET_KB * 1024
        Log.info("page_grow: held #{@held / 1024} KB (#{@kept.size} big, #{@small.size} small)")
      end
      check if @held >= TARGET_KB * 1024
    end
    clear_user_area
    @gfx.draw_text(8, 8, "held #{@held / 1024} KB", theme_fg)
    @gfx.present
    50
  end

  # Every kept string still holds what was written into it.
  def check
    bad = 0
    i = 0
    while i < @kept.size
      want = "a".ord + ((i + 1) % 26)
      s = @kept[i]
      bad += 1 if s.bytesize != BIG || s.getbyte(0) != want || s.getbyte(BIG - 1) != want
      i += 1
    end
    Log.info("page_grow: holding #{@held / 1024} KB, check #{bad == 0 ? 'ok' : "#{bad} bad"}")
  end
end
