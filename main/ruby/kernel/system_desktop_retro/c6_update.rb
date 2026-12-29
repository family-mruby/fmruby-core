# The stand-in for system_desktop/c6_update.rb in a firmware that does not
# update a C6: a Retro desktop, and one that speaks esp-hosted 1.x. Taken by
# main/CMakeLists.txt (mruby) and tools/spinel/gen_app_combined.rb (Spinel).
class SystemDesktopApp < FmrbApp
  def setup_c6_update
    nil
  end

  def c6_update_busy?
    false
  end

  def c6_update_offer(_text)
    false
  end

  def c6_update_how
    ""
  end

  def c6_update_net_h
    0
  end

  def c6_update_build_widgets
    nil
  end

  def c6_update_show_widgets(_on)
    nil
  end

  def c6_update_draw_net_row(_x, _y)
    nil
  end

  def c6_update_ask
    nil
  end

  def c6_update_answered(_action)
    nil
  end

  def c6_update_hold
    nil
  end

  def tick_c6_update
    nil
  end

  def c6_update_regions(_regions)
    nil
  end

  def draw_c6_update
    nil
  end

  def c6_update_tell_done
    false
  end
end
