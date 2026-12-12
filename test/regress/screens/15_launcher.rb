# frozen_string_literal: true
#
# The launcher's list moves by each of its three inputs, and the launcher puts
# an app on the desktop. Both broke on the Spinel desktop alone (2026-12-02):
# FmrbUI#value answered 0 for its scrollbar, so the bar's arrows did nothing,
# and the desktop icon file was built by appending to a frozen String
# literal, so Add to desktop wrote nothing. The list is the launcher's
# fixture (fixtures.rb: the built-ins, then twelve apps), one row more than
# the Retro launcher shows (4 x 3), so each input below has a row to move.
# The Modern launcher is 5 x 3 (launcher_layout) and holds the whole list,
# so the scroll is looked at on Retro only, under both engines.

LAUNCHER_SCENES_ON = %w[retro modern retro-mruby modern-mruby].freeze
LAUNCHER_SCROLL_ON = %w[retro retro-mruby].freeze

Regress::Screens.scene "launcher_scroll", on: LAUNCHER_SCROLL_ON do |s|
  list = s.launcher_list_rect
  s.open_launcher
  top = s.wait_stable
  s.mark
  s.click(*s.launcher_down_arrow)
  s.park
  s.wait_change(list, what: "the list scrolled by the scrollbar's arrow")
  s.wait_stable
  s.mark
  s.move(s.launcher_x + 100, s.launcher_y + 80)
  s.wheel 1
  s.park
  s.wait_same(top, list, what: "the list scrolled back by the wheel")
  s.mark
  # Right then left selects the first entry; four rows down is past the rows
  # in view, so the list follows the selection.
  s.key "right"
  s.key "left"
  4.times { s.key "down" }
  s.wait_change(list, what: "the list scrolled by the arrow keys")
  s.key "esc"
  s.wait_same(s.desktop_at_rest, s.below_menu_bar_rect, what: "the launcher closed")
end

# Kamon (the ninth entry: the two built-ins, then the fixture in label
# order; the App Store is "+ Store" at the end of the list) is not one of the
# default desktop icons, and on Retro the ninth icon. "d" puts the selected entry on the
# desktop, the same as the icon menu's Add to desktop; "d" again takes it
# off. /home/desktop.toml is put back after the configuration's scenes.
Regress::Screens.scene "launcher_add_desktop", on: LAUNCHER_SCENES_ON do |s|
  area = s.below_menu_bar_rect
  s.keep_desktop_icons
  select_kamon = lambda do
    s.open_launcher
    # right then left lands on the first entry whether one was selected
    # (the launcher can open with the first entry selected) or none was.
    s.key "right"
    s.key "left"
    # Kamon is entry 8 (from 0); the rows are launcher_cols wide.
    (8 / s.launcher_cols).times { s.key "down" }
    (8 % s.launcher_cols).times { s.key "right" }
  end
  select_kamon.call
  s.key "d"
  s.wait_log(/Desktop icons: added \/app\/demo\/kamon\.app\.rb/)
  # Kept in /home: the Spinel desktop logged "cannot write" here and the
  # icon was gone after the next boot.
  saved = File.read(Regress::Screens::SimDriver::DESKTOP_ICONS) rescue ""
  raise Regress::Screens::Failure, "/home/desktop.toml does not name kamon after Add to desktop" unless saved.include?("kamon.app.rb")
  s.confirm("/home/desktop.toml names kamon")
  s.key "esc"
  s.park
  s.wait_differs(s.desktop_at_rest, area, what: "Kamon's icon on the desktop")
  # Retro (318x224 with the NARYA v3's margins, as on the S3): the default
  # set fills the eight cells of the left half, so Kamon is the ninth and has
  # to show in the right half -- it used to be dropped without a word.
  if s.family == "retro"
    right = [s.w / 2, s.menu_bar_h, s.w / 2, s.h - s.menu_bar_h - 16]
    s.wait_differs(s.desktop_at_rest, right, what: "Kamon's icon in the right half")
  end
  select_kamon.call
  s.key "d"
  s.key "esc"
  s.park
  s.wait_same(s.desktop_at_rest, area, what: "the desktop without Kamon again")
end
