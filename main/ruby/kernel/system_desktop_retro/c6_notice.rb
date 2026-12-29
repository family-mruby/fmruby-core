# A Retro desktop's stand-in for system_desktop/c6_notice.rb: the radio is in
# the S3 itself, there is no C6 whose version could differ. Taken by
# main/CMakeLists.txt (mruby) and tools/spinel/gen_app_combined.rb (Spinel).
class SystemDesktopApp < FmrbApp
  def tick_c6_notice
    nil
  end

  def c6_refuses?
    false
  end

  def c6_label
    ""
  end

  def c6_config_note
    ""
  end

  def c6_about_rows
    0
  end

  def c6_draw_about_row(_x, _y)
    nil
  end
end
