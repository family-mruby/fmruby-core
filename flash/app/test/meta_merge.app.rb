# Metadata test (doc/codebase_tidy T1): this app had both a comment fence
# and an .app.toml, merged key by key. Since 2026-12-11 an app with an
# .app.toml is described by it alone (the fence is not read,
# doc/archive/launcher_curation/report/r2.md), so the attributes the fence gave are
# in the .app.toml now. Expected, as before: the launcher shows "MetaMerge"
# with the othello icon, and the window is 200x120 at x = 60.
class MetaMergeApp < FmrbApp
  def on_create
    Log.info("META: merge app up, window=#{@window_width}x#{@window_height} at #{@pos_x},#{@pos_y}")
    clear_user_area
    @gfx.draw_text(4, 4, "MetaMerge", theme_fg)
    @gfx.draw_text(4, 18,
                   "#{@window_width}x#{@window_height} at #{@pos_x},#{@pos_y}", theme_fg)
    @gfx.present
  end
end
