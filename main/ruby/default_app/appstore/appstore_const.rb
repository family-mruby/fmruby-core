# The App Store's constants: where its files are, the sizes of the window's
# parts and the fields of the list. The first of the store's parts, so every
# constant is there before another one is made from it.
#
# A part of AppStoreApp (appstore.app.rb), read before it.
class AppStoreApp < FmrbApp
  DEFAULT_BASE = "https://raw.githubusercontent.com/family-mruby/family-mruby-apps/main/"
  # Somewhere else to shop, for anyone trying a list before it is published
  # (and for checking that the digest actually refuses a bad one). One line
  # holding a URL that ends in a slash.
  BASE_FILE = "/home/appstore_base.txt"
  # More lists, one URL a line, read beside the main one. Written by the
  # "Lists" face.
  SOURCES_FILE = "/home/appstore_sources.txt"
  # "1" when apps in development are listed. Written by Config.
  DEV_FILE = "/home/appstore_show_dev.txt"
  # The key an install adds to the app's .app.toml when it came from a list
  # other than the main one.
  SOURCE_KEY = "store_source"
  INSTALL_ROOT = "/app/usr"
  SD_INSTALL_ROOT = "/mnt/sd/app/usr"
  CACHE_PATH = "/var/cache/launcher_index"

  # The height of a row of the lists
  ROW_H = 11
  # Somewhere the display side can be handed a file. /cache is what the rest
  # of the system uses for exactly this.
  PIC_DIR = "/cache/app/appstore"
  # The largest picture file the store takes from a list (what the official
  # list's validate allows, doc/store_pictures). It is held in the VM pool
  # while it is written out, and no display side reads a larger one.
  PIC_MAX_BYTES = 65536

  # What each machine gives an app, from fmrb_mem_config.h and the display
  # settings. The store has to know these to answer "does this fit here".
  ENV_INFO = {
    "retro"  => { w: 320, h: 240, pool: 500,  large: 1024 },
    "modern" => { w: 426, h: 240, pool: 1024, large: 2048 },
    "web"    => { w: 426, h: 240, pool: 1536, large: 3072 },
  }

  # ---- the window (appstore_draw.rb) ----
  # The tab row, user-area relative. A tab is its label and TAB_PAD around
  # it; the row's bottom line runs under every tab but the chosen one.
  TABS_TOP = 2
  TAB_ROW_H = 15
  TAB_PAD = 12
  TAB_LABELS = ["Find", "Installed", "Lists"]
  # The round arrow that reads the lists again, at the row's right end, and
  # the small Pictures box left of it (not on Retro)
  RELOAD_W = 16
  PIC_BOX_W = 54
  # The buttons of the Lists face and of the confirm
  BAR_H = 16
  BTN_W = 66
  BTN_GAP = 4
  # The gap between a row of buttons and the window's side borders, so a
  # button's box does not run into the frame line
  EDGE = 2
  # What is written about the selection: a head line, the description on
  # two lines, the row of what can be done with it (ACT_DY from the top of
  # the area), and the note on two lines (NOTE_DY).
  DETAIL_H = 68
  ACT_DY = 31
  ACT_H = 14
  NOTE_DY = 48
  # The action buttons' widths ("Remove SD" is the longest)
  ACT_W = 52
  ACT_SD_W = 64
  # Where an install goes, at the action row's right end: "to: (o)SD ( )int."
  CHOICE_W = 88
  # The longest list URL the bar takes (appstore_lists.rb, scroll_url)
  URL_MAX = 120
  # The pictures an app shows, at most, and the line under one
  # (appstore_pictures.rb)
  PIC_MAX_COUNT = 4
  PIC_FOOT = 12
  # The confirm's Yes (green) and its buttons' width
  CONFIRM_YES = 0x34
  CONFIRM_BTN_W = 40
  # The digits of a digest written out (appstore_stage.rb, to_hex)
  HEX = "0123456789abcdef"

  # ---- the list's format (appstore_lists.rb, parse_tsv) ----
  TSV_VERSION = "1"
  # The fields of an A line, in their order. requires and min_os came later,
  # at the end of the line, so an older store reads the rest as before; a
  # line without them leaves them off (empty). stage came after those, the
  # same way ("dev" for an app still being made). A Q line (id, version)
  # after an app's lines is the oldest version of that dependency the app
  # works with; a store before them skipped them. thumb_path and thumb_size
  # are empty since the 32x24 thumbnail went (2026-12); they keep their
  # places so the fields after them do not move for the stores that read
  # them by position. gems (the Ruby gems the app uses, comma-separated;
  # doc/rack_server N8) came after stage.
  A_FIELDS = %w[id version name name_ja description description_ja
                category author env min_width min_height
                heap_esp32 heap_linux sha256 base thumb_path thumb_size
                requires min_os stage gems sd_ok]
end
