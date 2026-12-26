#!/usr/bin/env ruby
# Host tests for FmrbUI (lib/gems/picoruby-fmrb-app/mrblib/fmrb-ui.rb).
#
# The widget set is pure Ruby over a handful of FmrbGfx calls, so the real
# file runs here against a recording stand-in. That buys a regression net for
# the geometry, the allocation rules and the event logic without docker, a
# firmware build or a device -- the things that make the sim tier slow enough
# that nobody runs it after a small change.
#
# What this cannot see: how it looks, and whether the graphics backend draws
# what the log says. Those stay with the simulator and the hardware.
#
#   ruby test/fmrb_ui/run.rb        (or: rake ui:test)

require_relative "fake_gfx"
# FmrbGfx's Ruby half: the corner radius (FmrbGfx::CORNER_R) the widgets read
load File.expand_path("../../lib/gems/picoruby-fmrb-app/mrblib/fmrb-gfx-common.rb", __dir__)
load File.expand_path("../../lib/gems/picoruby-fmrb-app/mrblib/fmrb-ui.rb", __dir__)
# Read on first use in the firmware (a lazy mrblib group); here, up front.
load File.expand_path("../../lib/gems/picoruby-fmrb-app/mrblib/fmrb-uitabs.rb", __dir__)

# --- geometry and the text size ------------------------------------------

g = FakeGfx.new(4)                      # the app left the canvas at size 4
ui = FmrbUI.new(FakeApp.new(g))
b = ui.button(:b, 0, 0, 60, 16, "GO")
check("default text size is 1", b.text_size, 1)
g.log.clear
ui.flush
# "GO" is 12px at size 1, centred in 60: x = 1 + (60 - 12) / 2
check("measured at its own size, not the app's", g.texts[0][1], 1 + (60 - 12) / 2)
check("drawn at its own size", g.texts[0][4], 1)
check("the app's size is handed back", g.current_text_size, 4)
check("one present", g.count(:present), 1)

g2 = FakeGfx.new(1)
ui2 = FmrbUI.new(FakeApp.new(g2))
big = ui2.label(:t, 0, 0, 100, 20, "Hi", align: :center, text_size: 2)
check("per-widget size", big.text_size, 2)
g2.log.clear
ui2.flush
t = g2.texts[0]
check("width scales", t[1], 1 + (100 - 24) / 2)
check("height scales", t[2], 11 + (20 - 16) / 2)
check("drawn at 2", t[4], 2)
check("restored to 1", g2.current_text_size, 1)

g3 = FakeGfx.new(1)
ui3 = FmrbUI.new(FakeApp.new(g3), text_size: 2)
check("container default", ui3.button(:x, 0, 0, 40, 20, "A").text_size, 2)
check("widget beats container", ui3.button(:y, 0, 0, 40, 20, "A", text_size: 1).text_size, 1)

g4 = FakeGfx.new(1)
ui4 = FmrbUI.new(FakeApp.new(g4))
ui4.button(:a, 0, 0, 40, 16, "A")
ui4.button(:b, 50, 0, 40, 16, "B")
g4.log.clear
ui4.flush
check("no size command when nothing differs", g4.count(:size), 0)

# --- paint: the widgets without the present -------------------------------

gpt = FakeGfx.new(1)
uipt = FmrbUI.new(FakeApp.new(gpt))
uipt.button(:go, 0, 0, 40, 16, "GO")
check("paint draws", uipt.paint, true)
check("paint does not present", gpt.count(:present), 0)
painted = gpt.log.dup
check("nothing is left for flush after paint", uipt.flush, false)
check("a second paint draws nothing", uipt.paint, false)
uipt.invalidate_all
gpt.log.clear
uipt.flush
check("flush draws the same, then presents", gpt.log.reject { |e| e[0] == :present }, painted)
check("flush presents once", gpt.count(:present), 1)

# --- events ---------------------------------------------------------------

# x, y in the window's coordinates; the event carries the area's (the default
# FakeApp's origin is (1, 11)), as app.c makes it.
def ev(type, x, y, button = 1) = { type: type, x: x - 1, y: y - 11, wx: x, wy: y, button: button }

g5 = FakeGfx.new(1)
ui5 = FmrbUI.new(FakeApp.new(g5))
ui5.button(:go, 0, 0, 40, 16, "GO")
check("press reports nothing", ui5.handle(ev(:mouse_down, 10, 15)), nil)
check("release on the widget reports it", ui5.handle(ev(:mouse_up, 10, 15)), :go)
ui5.handle(ev(:mouse_down, 10, 15))
check("release elsewhere reports nothing", ui5.handle(ev(:mouse_up, 200, 200)), nil)
check("a second release has nothing pressed", ui5.handle(ev(:mouse_up, 10, 15)), nil)
g5.log.clear
check("mouse_move is ignored", ui5.handle({ type: :mouse_move, x: 10, y: 15, button: 0 }), nil)
check("and draws nothing", g5.log.length, 0)
check("button 3 is ignored", ui5.handle(ev(:mouse_down, 10, 15, 3)), nil)

# --- event sequences ------------------------------------------------------
#
# Everything above feeds single events. A mouse sends pairs, and a widget can
# be right about each half and still wrong about the click: the scrollbar
# acted on the press and again on the release, so one click on an arrow
# scrolled two lines (doc/ui_widgets/issues_s3.md, symptom 4). Only counting
# how often a widget acts over a whole sequence catches that, so these checks
# count instead of looking at one return value.

# Feeds a sequence and keeps every answer, nils included. How often an id
# appears is how often that widget acted.
def feed(ui, seq)
  seq.map { |e| ui.handle(e) }
end

def fires(ui, seq, id) = feed(ui, seq).count(id)
def click_seq(x, y) = [ev(:mouse_down, x, y), ev(:mouse_up, x, y)]
# Pressed on the widget, released off it: the classic "changed my mind".
def cancel_seq(x, y) = [ev(:mouse_down, x, y), ev(:mouse_up, x + 300, y + 300)]

SEQ_OPTS = ["a", "b", "c", "d", "e", "f"].freeze

gs = FakeGfx.new(1)
uis = FmrbUI.new(FakeApp.new(gs))
uis.button(:btn, 0, 0, 40, 16, "B")
uis.toggle(:tog, 0, 20, 40, 16, "T")
uis.stepper(:stp, 0, 40, 66, 14, 3, 1, 99)
uis.text_field(:fld, 0, 60, 60, 12, "")
uis.label(:lbl, 0, 80, 40, 10, "L")
uis.enum(:enm, 0, 100, 90, 14, SEQ_OPTS)
uis.scrollbar(:sb, 100, 0, 10, 100, 50, 10)

BTN_XY  = [10, 15]      # button
TOG_XY  = [10, 35]      # toggle
STP_XY  = [60, 55]      # stepper, right arrow
FLD_XY  = [10, 75]      # text field
LBL_XY  = [10, 95]      # label
ENM_XY  = [85, 115]     # enum, right arrow
SBU_XY  = [105, 15]     # scrollbar, up arrow
SBD_XY  = [105, 105]    # scrollbar, down arrow

check("one click on a button acts once", fires(uis, click_seq(*BTN_XY), :btn), 1)
check("one click on a toggle acts once", fires(uis, click_seq(*TOG_XY), :tog), 1)
check("one click on a stepper acts once", fires(uis, click_seq(*STP_XY), :stp), 1)
check("one click on an enum acts once", fires(uis, click_seq(*ENM_XY), :enm), 1)
# A field is not a control that fires: the click only takes the focus, and
# the value is reported when Enter says so.
check("clicking a field acts not at all", fires(uis, click_seq(*FLD_XY), :fld), 0)
enter = { type: :key_down, character: 13, keycode: 0, x: 0, y: 0, button: 0 }
check("and Enter acts once", fires(uis, [enter], :fld), 1)
check("a label never acts", feed(uis, click_seq(*LBL_XY)).compact, [])

# Released away from the widget: nothing happened at all.
check("a cancelled button click acts none", fires(uis, cancel_seq(*BTN_XY), :btn), 0)
check("a cancelled toggle click acts none", fires(uis, cancel_seq(*TOG_XY), :tog), 0)
check("a cancelled stepper click acts none", fires(uis, cancel_seq(*STP_XY), :stp), 0)
check("a cancelled enum click acts none", fires(uis, cancel_seq(*ENM_XY), :enm), 0)
check("the toggle kept its state", uis.on?(:tog), true)

# Nothing is left behind between clicks: two clicks act twice.
check("two clicks on a button", fires(uis, click_seq(*BTN_XY) + click_seq(*BTN_XY), :btn), 2)
check("two clicks on a toggle", fires(uis, click_seq(*TOG_XY) + click_seq(*TOG_XY), :tog), 2)
check("and it is back where it was", uis.on?(:tog), true)
check("two clicks on a stepper", fires(uis, click_seq(*STP_XY) + click_seq(*STP_XY), :stp), 2)
check("two clicks on an enum", fires(uis, click_seq(*ENM_XY) + click_seq(*ENM_XY), :enm), 2)

# A scrollbar fires on the press and must stay quiet on the release. Before
# the fix both halves acted, so this said 2 and the list jumped two lines.
sbw = uis.find(:sb)
sbw.set_value(5)
seq = click_seq(*SBD_XY)
answers = feed(uis, seq)
check("the press acts", answers[0], :sb)
check("the release does not", answers[1], nil)
check("one arrow click acts once", answers.count(:sb), 1)
check("and moved exactly one line", sbw.value, 6)
check("two arrow clicks act twice", fires(uis, click_seq(*SBD_XY) + click_seq(*SBD_XY), :sb), 2)
check("and moved two lines", sbw.value, 8)
check("the up arrow too", fires(uis, click_seq(*SBU_XY), :sb), 1)
check("upwards", sbw.value, 7)
# Held at the end of the range it moves nothing, so it says nothing either --
# on both halves of the click.
sbw.set_value(0)
check("no answer with nowhere to go", feed(uis, click_seq(*SBU_XY)).compact, [])
check("and it stayed", sbw.value, 0)

# --- toggles and groups ---------------------------------------------------

g6 = FakeGfx.new(1)
ui6 = FmrbUI.new(FakeApp.new(g6))
ui6.toggle(:t1, 0, 0, 40, 16, "1", group: :g, on: true)
ui6.toggle(:t2, 50, 0, 40, 16, "2", group: :g)
ui6.toggle(:free, 0, 20, 40, 16, "F")
ui6.handle(ev(:mouse_down, 60, 15))
check("picking one reports it", ui6.handle(ev(:mouse_up, 60, 15)), :t2)
check("the group's other one went off", ui6.on?(:t1), false)
check("the picked one is on", ui6.on?(:t2), true)
ui6.handle(ev(:mouse_down, 60, 15))
ui6.handle(ev(:mouse_up, 60, 15))
check("pressing it again keeps it on", ui6.on?(:t2), true)
ui6.handle(ev(:mouse_down, 10, 35))
ui6.handle(ev(:mouse_up, 10, 35))
check("an ungrouped toggle flips", ui6.on?(:free), true)
ui6.set_on(:t1, true)
check("set_on applies the group too", ui6.on?(:t2), false)

# --- stepper --------------------------------------------------------------

g7 = FakeGfx.new(1)
ui7 = FmrbUI.new(FakeApp.new(g7))
st = ui7.stepper(:s, 0, 0, 66, 14, 3, 1, 9)
st.suffix = "/9"
check("stepper text", st.text, "3/9")
ui7.handle(ev(:mouse_down, 3, 15))              # left arrow
check("left half steps down", ui7.handle(ev(:mouse_up, 3, 15)), :s)
check("value moved", st.value, 2)
ui7.handle(ev(:mouse_down, 63, 15))             # right arrow
ui7.handle(ev(:mouse_up, 63, 15))
check("right half steps up", st.value, 3)
ui7.handle(ev(:mouse_down, 33, 15))             # the value field, neither half
check("the middle does nothing", ui7.handle(ev(:mouse_up, 33, 15)), nil)
st.set_value(9)
ui7.handle(ev(:mouse_down, 63, 15))
check("no report at the end of the range", ui7.handle(ev(:mouse_up, 63, 15)), nil)
st.set_range(1, 2)
check("set_range pulls the value in", st.value, 2)
check("and rebuilds the text", st.text, "2/9")

# --- enum -----------------------------------------------------------------

OPTS = ["light", "dark", "classic"].freeze
g8 = FakeGfx.new(1)
ui8 = FmrbUI.new(FakeApp.new(g8))
en = ui8.enum(:theme, 0, 0, 90, 14, OPTS, index: 1)
check("enum starts at the index given", en.value, 1)
check("enum shows that entry", en.option_text, "dark")
check("the container can read it", ui8.option_text(:theme), "dark")
check("its range comes from the table", [en.min, en.max], [0, 2])
ui8.handle(ev(:mouse_down, 87, 15))
check("stepping reports it", ui8.handle(ev(:mouse_up, 87, 15)), :theme)
check("moved on", en.value, 2)
check("text followed", en.option_text, "classic")
ui8.handle(ev(:mouse_down, 87, 15))
check("no wrap at the last entry", ui8.handle(ev(:mouse_up, 87, 15)), nil)
# The point of Enum over Stepper: moving it builds no string.
check("shows the table's own object", en.option_text.equal?(OPTS[2]), true)
en0 = ui8.enum(:empty, 0, 20, 90, 14, [].freeze)
check("an empty table is survivable", [en0.value, en0.min, en0.max], [0, 0, 0])

# --- background, visibility, redraw ---------------------------------------

g9 = FakeGfx.new(1)
ui9 = FmrbUI.new(FakeApp.new(g9), bg: 0x12)
lb = ui9.label(:l, 0, 0, 30, 10, "x")
check("bg reaches the widget", lb.bg, 0x12)
g9.log.clear
ui9.flush
check("a label paints that bg", g9.log[0], [:fill, 1, 11, 30, 10, 0x12])
check("a label's ink is the theme's text", g9.texts[0][5], FmrbUI::C_TEXT)
lc = ui9.label(:lc, 0, 40, 30, 10, "c", color: 0x03)
g9.log.clear
ui9.flush
check("color: is the label's ink", g9.texts[0][5], 0x03)
lc.enabled = false
ui9.invalidate_all
g9.log.clear
ui9.flush
check("a disabled label still greys out", g9.texts.last[5], FmrbUI::C_BORDER)
ui9.set_visible(:l, false)
g9.log.clear
ui9.flush
check("a hidden widget's hole uses it too", g9.log[0], [:fill, 1, 11, 30, 10, 0x12])
g9.log.clear
check("a clean flush draws nothing", ui9.flush, false)
check("and does not present", g9.count(:present), 0)
ui9.set_text(:l, "x")
check("the same text is not a change", ui9.flush, false)
ui9.set_visible(:l, true)
ui9.set_text(:l, "y")
check("a different text is", ui9.flush, true)

# --- bg_painter: whose ground is it ---------------------------------------
#
# Painting the hole of a hidden widget with one colour is a lie wherever the
# ground is a picture: on the desktop it left white boxes over the wallpaper
# (doc/ui_widgets/issues_s3.md, symptom 2). With a painter the app is asked
# for that rectangle instead.

gp = FakeGfx.new(1)
painter = FakeBgPainter.new
uip = FmrbUI.new(FakeApp.new(gp), bg_painter: painter)
uip.button(:a, 0, 0, 40, 16, "A")
uip.flush
gp.log.clear
uip.set_visible(:a, false)
check("the flush drew something", uip.flush, true)
check("the app was asked for the hole", painter.calls, [[0, 0, 40, 16]])
check("and no bg rectangle went out", gp.count(:fill), 0)
check("still one present", gp.count(:present), 1)
# Only holes go to the painter; a visible widget paints itself as before.
painter.calls.clear
gp.log.clear
uip.set_visible(:a, true)
uip.flush
check("a shown widget is not the painter's business", painter.calls, [])
check("it painted itself", gp.count(:fill) > 0, true)

# Without a painter nothing changes: the hole is the bg colour, as it was.
gq = FakeGfx.new(1)
uiq = FmrbUI.new(FakeApp.new(gq), bg: 0x12)
uiq.button(:a, 0, 0, 40, 16, "A")
uiq.flush
gq.log.clear
uiq.set_visible(:a, false)
uiq.flush
check("no painter, the old fill", gq.log[0], [:fill, 1, 11, 40, 16, 0x12])

# --- the container tells the app it exists ---------------------------------
#
# clear_user_area wipes the widgets off the screen along with everything else,
# so the base class marks them for redraw afterwards. It can only do that if
# it knows about them, and the app should not have to wire that up (forgetting
# invalidate_all after a wipe was one of the contracts stage 3 removes).

ga = FakeGfx.new(1)
appa = FakeApp.new(ga)
uia = FmrbUI.new(appa)
check("the app was told", appa.attached_uis, [uia])
uib = FmrbUI.new(appa)
check("a second page is told too", appa.attached_uis.length, 2)

# --- widgets outside the window say so --------------------------------------
#
# Getting the coordinate system wrong is silent: the widget is simply drawn
# somewhere else, or half off the screen. A dialog's buttons sat eleven pixels
# below their panel that way. Creation is the one place a check is free, so
# that is where it is.

gw = FakeGfx.new(1)
uiw = FmrbUI.new(FakeApp.new(gw, 1, 11, 100, 60))
Log.warnings.clear
uiw.button(:inside, 0, 0, 40, 16, "A")
check("a widget that fits is quiet", Log.warnings, [])
uiw.button(:below, 0, 40, 40, 16, "B")     # 40 + 16 = 56 > 48 (the area of 100x60)
check("one hanging off the bottom warns", Log.warnings.length, 1)
check("and names it", Log.warnings[0].include?("below"), true)
check("with its rectangle", Log.warnings[0].include?("(0,40,40,16)"), true)
Log.warnings.clear
uiw.label(:right, 70, 0, 40, 10, "R")      # 70 + 40 = 110 > 98
check("off the right edge warns too", Log.warnings.length, 1)
Log.warnings.clear
# move is the runtime path (the monitor repositions rows as tasks come and
# go), so it stays silent rather than building a string there.
uiw.move(:inside, 0, 300, 40, 16)
check("move does not warn", Log.warnings, [])

# --- accent ----------------------------------------------------------------

g14 = FakeGfx.new(1)
ui14 = FmrbUI.new(FakeApp.new(g14))
ui14.button(:plain, 0, 0, 40, 16, "P")
ui14.button(:green, 0, 20, 40, 16, "G", accent: 0x34)
ui14.toggle(:tog, 0, 40, 40, 16, "T", on: true, accent: 0xC0)
g14.log.clear
ui14.flush
fills = g14.log.select { |e| e[0] == :rrect }
check("a plain button uses the theme", fills[0][6], FmrbConst::THEME_BUTTON)
check("an accented one uses its colour", fills[1][6], 0x34)
check("an accented toggle replaces the highlight", fills[2][6], 0xC0)

# --- rounded corners ---------------------------------------------------------
#
# A box is drawn with radius FmrbGfx::CORNER_R, after its top and bottom rows
# are put back to bg: the corners the box leaves out show the ground, not
# whatever was there before. The stepper's arrows are rounded boxes reaching
# under the value box, so only its four outer corners are round.
gr = FakeGfx.new(1)
uir = FmrbUI.new(FakeApp.new(gr))
uir.button(:b, 0, 0, 40, 16, "B")
uir.stepper(:s, 0, 20, 60, 14, 5, 0, 9)
gr.log.clear
uir.flush
r = FmrbGfx::CORNER_R
bgc = FmrbConst::THEME_WINDOW_BG
check("round: the button's corners are cleared first",
      gr.log[0, 4],
      [[:fill, 1, 11, 40, r, bgc], [:fill, 1, 11 + 16 - r, 40, r, bgc],
       [:rrect, 1, 11, 40, 16, r, FmrbConst::THEME_BUTTON],
       [:rrect_line, 1, 11, 40, 16, r, FmrbConst::THEME_BORDER]])
st = gr.log.drop_while { |e| e != [:fill, 1, 31, 60, r, bgc] }
check("round: the stepper's left arrow reaches under the value box",
      st.include?([:rrect, 1, 31, 14 + r, 14, r, FmrbConst::THEME_BUTTON]), true)
check("round: the right arrow too",
      st.include?([:rrect, 1 + 60 - 14 - r, 31, 14 + r, 14, r, FmrbConst::THEME_BUTTON]), true)
iv = st.index([:fill, 1 + 14 - 1, 31, 60 - 28 + 2, 14, FmrbConst::THEME_BORDER])
ia = st.index([:rrect_line, 1 + 60 - 14 - r, 31, 14 + r, 14, r, FmrbConst::THEME_BORDER])
check("round: the value box goes over the arrows", !iv.nil? && !ia.nil? && iv > ia, true)
check("round: the value box's inside",
      st.include?([:fill, 1 + 14 + 1, 32, 60 - 28 - 2, 12, bgc]), true)
# On an accent the text goes light; on the pale theme highlight it stays dark,
# which is the whole reason the colour is worth having.
check("text on an accented toggle is light", g14.texts[2][5], FmrbConst::THEME_TEXT_LIGHT)
g14.log.clear
ui14.toggle(:tog2, 0, 60, 40, 16, "T2", on: true)
ui14.flush
check("text on the plain highlight stays dark", g14.texts[0][5], FmrbConst::THEME_TEXT)

# --- invalidate_all leaves hidden widgets alone ----------------------------
#
# It used to dirty every widget, so the next flush painted a background
# rectangle wherever each hidden one sat -- at (0, 0) for anything not yet
# moved. That is the white box that showed up on the desktop.
g15 = FakeGfx.new(1)
ui15 = FmrbUI.new(FakeApp.new(g15))
ui15.button(:shown, 0, 40, 40, 16, "S")
ui15.button(:never, 0, 0, 40, 16, "N")
ui15.set_visible(:never, false)
ui15.flush                                # settle both
g15.log.clear
ui15.invalidate_all
ui15.flush
fills = g15.log.select { |e| e[0] == :rrect }
check("only the visible one is repainted", fills.length, 1)
check("nothing lands on the hidden one's rectangle",
      g15.log.select { |e| e[0] == :fill && e[2] < 11 + 40 }, [])
check("and not at the origin", fills[0][2], 11 + 40)
# Taking one away still paints its hole exactly once.
ui15.set_visible(:shown, false)
g15.log.clear
ui15.flush
check("hiding paints the hole", g15.log[0], [:fill, 1, 51, 40, 16, FmrbConst::THEME_WINDOW_BG])
g15.log.clear
ui15.invalidate_all
check("and not again afterwards", ui15.flush, false)

# --- holes are painted before widgets --------------------------------------
#
# The storage dialog swaps Clear/Close for Yes/No over the same strip. Filling
# a hole in widget order put the later pair's holes on top of the earlier
# pair's freshly drawn buttons, cutting letters out of them ("Clea_e"). No app
# can avoid it by ordering its widgets: reversing them only moves the damage
# to the other direction of the swap. So flush paints every hole first.

def swap_log(g, ui, hide, show)
  g.log.clear
  ui.set_visible(hide, false)
  ui.set_visible(show, true)
  ui.flush
  g.log
end

g16 = FakeGfx.new(1)
ui16 = FmrbUI.new(FakeApp.new(g16))
ui16.button(:first, 0, 0, 60, 16, "First")     # created earlier
ui16.button(:second, 20, 0, 60, 16, "Second")  # created later, overlapping
ui16.set_visible(:second, false)
ui16.flush                                      # settle: first shown

# Later widget in, earlier one out: the hole was always after in this order.
log = swap_log(g16, ui16, :first, :second)
hole = log.index([:fill, 1, 11, 60, 16, FmrbConst::THEME_WINDOW_BG])
drawn = log.index { |e| e[0] == :text }
check("the hole of the one going away is painted", hole.nil?, false)
check("and before the one coming in is drawn", hole < drawn, true)

# The other direction, which reordering the widgets would have broken instead.
log = swap_log(g16, ui16, :second, :first)
hole = log.index([:fill, 21, 11, 60, 16, FmrbConst::THEME_WINDOW_BG])
drawn = log.index { |e| e[0] == :text }
check("the same the other way round", hole.nil?, false)
check("still hole first", hole < drawn, true)
check("one present for the pair", g16.count(:present), 1)

# --- scrollbar ------------------------------------------------------------

g10 = FakeGfx.new(1)
ui10 = FmrbUI.new(FakeApp.new(g10))
# The rect is the bar: 10 wide, 100 tall, at user-area (0, 0) -> (1, 11).
sb = ui10.scrollbar(:sb, 0, 0, 10, 100, 50, 10)
check("starts where told", sb.value, 0)
check("knows the list size", [sb.total, sb.visible_count], [50, 10])
check("it is needed", sb.active?, true)
# At the top there is nowhere to go, so pressing up moves nothing and, like
# every other widget, says nothing. It is still held, which is what an app
# repeating the scroll watches.
check("pressing up at the top reports nothing", ui10.handle(ev(:mouse_down, 5, 15)), nil)
check("and moves nothing", sb.value, 0)
check("direction is up while held", ui10.direction(:sb), -1)
ui10.handle(ev(:mouse_up, 5, 15))
# Away from the top it reports on the press, unlike a button.
sb.set_value(5)
check("pressing up reports at once", ui10.handle(ev(:mouse_down, 5, 15)), :sb)
check("and has already moved", sb.value, 4)
ui10.handle(ev(:mouse_up, 5, 15))
sb.set_value(0)
check("released, no direction", ui10.direction(:sb), 0)
check("the bottom arrow scrolls down", (ui10.handle(ev(:mouse_down, 5, 105)); sb.value), 1)
check("direction is down while held", ui10.direction(:sb), 1)
ui10.handle(ev(:mouse_up, 5, 105))
check("release reports nothing", ui10.handle(ev(:mouse_up, 5, 105)), nil)
# Below the thumb pages down, above it pages up.
sb.set_value(25)
check("clicking below the thumb goes down", (ui10.handle(ev(:mouse_down, 5, 100)); sb.value), 26)
ui10.handle(ev(:mouse_up, 5, 100))
sb.set_value(25)
check("clicking above it goes up", (ui10.handle(ev(:mouse_down, 5, 25)); sb.value), 24)
ui10.handle(ev(:mouse_up, 5, 25))
check("cannot go past the end", (sb.set_value(999); sb.value), 40)
check("nor before the start", (sb.set_value(-5); sb.value), 0)
# Everything fits: no bar, and clicks fall through to whatever is underneath.
sb.set_range(8, 10)
check("not needed when it all fits", sb.active?, false)
check("and it stops taking clicks", sb.hit?(4, 4), false)
check("a click passes through", ui10.handle(ev(:mouse_down, 5, 15)), nil)
sb.set_range(50, 10)
check("needed again", sb.active?, true)
check("range change pulls the value in", (sb.set_value(45); sb.set_range(20, 10); sb.value), 10)

# Drawing: the bar paints its arrows and thumb, and paints nothing but the
# background when it is not needed. (draw_line was missing from FakeGfx until
# a text field's caret hit it -- the bar's drawing had never been exercised.)
sb.set_range(50, 10)
g10.log.clear
sb.dirty = true
ui10.flush
check("the bar draws two arrows and a thumb",
      [g10.count(:tri), g10.count(:rrect), g10.count(:line), g10.count(:rect)], [2, 1, 1, 0])
# The thumb keeps one pixel clear on both sides: the line is at x 1 (user
# area 0), the track is x 2..10, the thumb x 3..9.
check("the thumb is centred inside the line",
      g10.log.find { |e| e[0] == :rrect }.values_at(1, 3, 5), [3, 7, 3])
check("the arrows are centred on it too",
      g10.log.select { |e| e[0] == :tri }.map { |e| e[1] }, [6, 6])
sb.set_range(5, 10)
g10.log.clear
sb.dirty = true
ui10.flush
check("and only the background when it fits", g10.count(:fill), 1)
check("with no arrows", g10.count(:line) + g10.count(:tri), 0)
sb.set_range(50, 10)

# A held arrow lights the button right of the line, not the line itself.
g10.log.clear
ui10.handle(ev(:mouse_down, 5, 105))
ui10.flush
check("a held arrow lights right of the line",
      g10.log.include?([:fill, 2, 101, 9, 10, FmrbConst::THEME_HIGHLIGHT]), true)
ui10.handle(ev(:mouse_up, 5, 105))

# In a resizable window a bar that runs into the bottom-right corner stops
# above it (the resize mark and the kernel's grab are there); one the app
# already stopped short is not cut again. FakeApp 320x240 at (1, 11): the
# user area is 318x228, the corner 9, so it starts at (309, 219).
gc = FakeGfx.new(1)
appc = FakeApp.new(gc)
appc.resize_corner = 9
uic = FmrbUI.new(appc)
full = uic.scrollbar(:full, 308, 0, 10, 228, 50, 10)
short = uic.scrollbar(:short, 308, 0, 10, 219, 50, 10)
left = uic.scrollbar(:left, 0, 0, 10, 228, 50, 10)
uic.flush
downs = gc.log.select { |e| e[0] == :tri && e[2] > e[4] }.map { |e| [e[1], e[2]] }
check("the down arrow sits above the corner, once cut",
      downs, [[314, 11 + 219 - 3], [314, 11 + 219 - 3], [6, 11 + 228 - 3]])
check("nothing is drawn in the corner",
      gc.log.any? { |e| e[1].is_a?(Integer) && e[1] >= 310 && e[2].is_a?(Integer) && e[2] >= 230 && e[0] != :present }, false)
# The left line goes on down to the bottom of the area under a bar that
# stops on the corner, cut there or placed there; nothing else does. A bar
# that ends higher up (the shell's, above its prompt) keeps its own end.
lines = gc.log.select { |e| e[0] == :line }.map { |e| [e[1], e[2], e[4]] }
check("the left line runs to the bottom past the corner",
      lines, [[309, 11, 11 + 227], [309, 11, 11 + 227], [1, 11, 11 + 227]])
gh = FakeGfx.new(1)
apph = FakeApp.new(gh)
apph.resize_corner = 9
uih = FmrbUI.new(apph)
hb = uih.scrollbar(:sb, 308, 0, 10, 200, 50, 10)
uih.flush
check("a bar ending above the corner keeps its end",
      gh.log.select { |e| e[0] == :line }.map { |e| e[4] }, [11 + 199])
# With everything fitting, the line below is painted out with the bar.
gc.log.clear
short.set_range(5, 10)
uic.flush
check("an idle bar paints its line below out too",
      gc.log.include?([:fill, 309, 11 + 219, 1, 9, uic.instance_variable_get(:@bg)]), true)
# Presses, on a bar of its own (the three above overlap). Window y 230 is
# user y 219, the first row of the corner.
appp = FakeApp.new(FakeGfx.new(1))
appp.resize_corner = 9
uicp = FmrbUI.new(appp)
barp = uicp.scrollbar(:sb, 308, 0, 10, 228, 50, 10)
check("a press in the corner is not the bar's", uicp.handle(ev(:mouse_down, 313, 235)), nil)
check("nor held", barp.direction, 0)
uicp.handle(ev(:mouse_up, 313, 235))
check("the arrow above it is", (uicp.handle(ev(:mouse_down, 313, 225)); barp.direction), 1)
uicp.handle(ev(:mouse_up, 313, 225))
check("a fixed window keeps the whole height",
      (gf = FakeGfx.new(1); uf = FmrbUI.new(FakeApp.new(gf));
       uf.scrollbar(:sb, 308, 0, 10, 228, 50, 10); uf.flush;
       gf.log.select { |e| e[0] == :tri }.map { |e| e[2] }.max), 11 + 228 - 3)

# One click is one step. The release must not act again: the press already
# did, and doing both scrolled twice per click.
sb.set_value(10)
ui10.handle(ev(:mouse_down, 5, 105))          # bottom arrow
check("the press moved it once", sb.value, 11)
check("the release adds nothing", ui10.handle(ev(:mouse_up, 5, 105)), nil)
check("and the value is still one on", sb.value, 11)

# The other widgets still report on release, not on press.
g11 = FakeGfx.new(1)
ui11 = FmrbUI.new(FakeApp.new(g11))
ui11.button(:b, 0, 0, 40, 16, "B")
check("a button still says nothing on press", ui11.handle(ev(:mouse_down, 10, 15)), nil)

# --- text field ------------------------------------------------------------

def key(ch, keycode = 0) = { type: :key_down, character: ch, keycode: keycode, x: 0, y: 0, button: 0 }

g12 = FakeGfx.new(1)
ui12 = FmrbUI.new(FakeApp.new(g12))
tf = ui12.text_field(:name, 0, 0, 100, 12, "song", max: 8)
ui12.button(:save, 0, 20, 40, 12, "Save")
check("starts with the text given", ui12.field_text(:name), "song")
check("nobody has the focus yet", ui12.focused, nil)
# A key with nothing focused is ignored, exactly as before text fields existed.
check("a key goes nowhere unfocused", ui12.handle(key(65)), nil)
check("and changed nothing", ui12.field_text(:name), "song")

ui12.handle(ev(:mouse_down, 10, 15))
# Focusing is not confirming: the click must not look like Enter, or an app
# acts on a half-typed value.
check("clicking a field reports nothing", ui12.handle(ev(:mouse_up, 10, 15)), nil)
check("but it does focus it", ui12.focused, :name)
check("typing appends", (ui12.handle(key(115)); ui12.field_text(:name)), "songs")
check("a printable key reports nothing", ui12.handle(key(116)), nil)
check("backspace takes from the end", (ui12.handle(key(8)); ui12.field_text(:name)), "songs")
check("Enter reports the field", ui12.handle(key(13)), :name)
check("the text survives Enter", ui12.field_text(:name), "songs")
check("control codes are ignored", (ui12.handle(key(7)); ui12.field_text(:name)), "songs")
# max is a limit, not a suggestion.
ui12.handle(key(122)); ui12.handle(key(122)); ui12.handle(key(122)); ui12.handle(key(122))
check("stops at max", ui12.field_text(:name), "songszzz")
check("escape drops the focus", (ui12.handle(key(27)); ui12.focused), nil)
check("and the keys stop landing", (ui12.handle(key(97)); ui12.field_text(:name)), "songszzz")

# Japanese comes as the UTF-8 bytes of each character, one key_down a byte
# (the IME and kana mode both). The field takes whole characters only.
def bytes_of(str) = str.bytes.map { |b| key(b) }

g14 = FakeGfx.new(1)
ui14 = FmrbUI.new(FakeApp.new(g14))
ui14.text_field(:jp, 0, 0, 100, 12, "", max: 9)
ui14.focus(:jp)
bs = bytes_of("\u3042")                              # one kana, three bytes
ui14.handle(bs[0]); ui14.handle(bs[1])
check("half a character is not taken", ui14.field_text(:jp), "")
ui14.handle(bs[2])
check("the whole character is", ui14.field_text(:jp), "\u3042")
bytes_of("\u65e5\u672c").each { |e| ui14.handle(e) }
ui14.handle(key(97))
check("kanji and ASCII mix", ui14.field_text(:jp), "\u3042\u65e5\u672ca")
ui14.handle(key(8))
check("backspace takes the ASCII", ui14.field_text(:jp), "\u3042\u65e5\u672c")
ui14.handle(key(8))
check("backspace takes a whole kanji, not a byte", ui14.field_text(:jp), "\u3042\u65e5")
check("and leaves valid UTF-8", ui14.field_text(:jp).valid_encoding?, true)
# max counts cells: two kana are 4 of 9; three more would make 10.
bytes_of("\u3044\u3046").each { |e| ui14.handle(e) }
check("full-width costs two cells", ui14.field_text(:jp), "\u3042\u65e5\u3044\u3046")
bytes_of("\u3048").each { |e| ui14.handle(e) }
check("one that does not fit is refused", ui14.field_text(:jp), "\u3042\u65e5\u3044\u3046")
ui14.handle(key(122))
check("but one ASCII cell still fits", ui14.field_text(:jp), "\u3042\u65e5\u3044\u3046z")
# Half-width katakana is drawn in a half cell and costs one.
ui14.set_field_text(:jp, "abcdefgh")
bytes_of("\uff71").each { |e| ui14.handle(e) }
check("half-width katakana costs one cell", ui14.field_text(:jp), "abcdefgh\uff71")
# A key in the middle of a character drops the half-built one.
ui14.set_field_text(:jp, "")
bs = bytes_of("\u3042")
ui14.handle(bs[0]); ui14.handle(key(98)); ui14.handle(bs[1]); ui14.handle(bs[2])
check("an interrupted character is dropped", ui14.field_text(:jp), "b")
check("no stray bytes", ui14.field_text(:jp).valid_encoding?, true)
# The caret sits after the drawn width: a kanji is 8 px at size 1 (the
# area starts at x = 1).
ui14.set_field_text(:jp, "a\u3042")
g14.log.clear
ui14.flush
line = g14.log.find { |e| e[0] == :line }
check("caret after the full-width glyph", line && line[1], 1 + 2 + 6 + 8)

# Clicking something that cannot hold the focus takes it away.
ui12.focus(:name)
check("focus by id works", ui12.focused, :name)
ui12.handle(ev(:mouse_down, 10, 35))
ui12.handle(ev(:mouse_up, 10, 35))
check("clicking a button clears the focus", ui12.focused, nil)

# Two fields: the focus moves, it does not spread.
g13 = FakeGfx.new(1)
ui13 = FmrbUI.new(FakeApp.new(g13))
a = ui13.text_field(:a, 0, 0, 60, 12, "")
b = ui13.text_field(:b, 0, 20, 60, 12, "")
ui13.focus(:a)
ui13.handle(key(120))
ui13.handle(ev(:mouse_down, 10, 35))
ui13.handle(ev(:mouse_up, 10, 35))
check("the second field has it", ui13.focused, :b)
check("the first gave it up", a.focused?, false)
ui13.handle(key(121))
check("typing lands in the focused one", [a.field_text, b.field_text], ["x", "y"])

# The caret is drawn only while focused, and never blinks: one draw per change.
g13.log.clear
ui13.flush
check("the focused field draws one caret", g13.count(:line), 1)
check("a settled field redraws nothing", ui13.flush, false)
ui13.focus(nil)
g13.log.clear
ui13.flush
check("no caret once the focus is gone", g13.count(:line), 0)

# --- tabs -----------------------------------------------------------------
#
# The App Store's row (doc/rack_server N13): at y 2, 15 high, over the area's
# width. Find is 4 * 6 + 12 = 36 wide, Installed 9 * 6 + 12 = 66, Lists 42,
# 2 px apart.

def skey(sc) = { type: :key_down, character: 0, keycode: 0, scancode: sc, x: 0, y: 0, button: 0 }

gt = FakeGfx.new(1)
uit = FmrbUI.new(FakeApp.new(gt))
tb = uit.tabs(:tabs, 0, 2, 278, 15, ["Find", "Installed", "Lists"])
uit.button(:after, 200, 40, 40, 16, "B")
check("tabs start on the first", uit.value(:tabs), 0)
gt.log.clear
uit.flush
# Canvas coordinates: the area starts at (1, 11), so the row's top is 13
# and its line 27.
check("tabs: the tabs' columns are cleared, not the whole row",
      gt.log.find { |e| e[0] == :fill }, [:fill, 1, 13, 148, 14, 0xFF])
check("tabs: the line runs the whole width", gt.log.include?([:line, 1, 27, 278, 27, 0x60]), true)
check("tabs: the chosen one is open at the bottom", gt.log.include?([:line, 2, 27, 35, 27, 0xFF]), true)
check("tabs: the chosen one has the band", gt.log.include?([:fill, 2, 13, 34, 2, 0xEE]), true)
check("tabs: the others start lower", gt.log.include?([:line, 40, 15, 103, 15, 0x60]), true)
check("tabs: their top corners are left out", gt.log.include?([:line, 39, 16, 39, 27, 0x60]), true)
check("tabs: labels centred, chosen dark, others faint",
      gt.texts.first(3).map { |t| [t[1], t[2], t[3], t[5]] },
      [[7, 16, "Find", 0x00], [45, 18, "Installed", 0x60], [113, 18, "Lists", 0x60]])

check("tabs: a click on the second chooses it", fires(uit, click_seq(80, 20), :tabs), 1)
check("tabs: value is its index", uit.value(:tabs), 1)
check("tabs: the chosen tab again reports nothing", fires(uit, click_seq(80, 20), :tabs), 0)
check("tabs: a cancelled click reports nothing", fires(uit, cancel_seq(140, 20), :tabs), 0)
check("tabs: and keeps the choice", uit.value(:tabs), 1)
check("tabs: right of the tabs is not the widget's", uit.find(:tabs).hit?(200, 8), false)
check("tabs: a click in the gap is nobody's", fires(uit, click_seq(38, 20), :tabs), 0)
check("tabs: the gap's click was not a tab", uit.value(:tabs), 1)
check("tabs: a click on the third", fires(uit, click_seq(140, 20), :tabs), 1)
gt.log.clear
uit.flush
check("tabs: a choice redraws the row once", gt.count(:present), 1)
check("tabs: the third is open now", gt.log.include?([:line, 108, 27, 147, 27, 0xFF]), true)
check("tabs: nothing more to draw", uit.flush, false)
# The click gave the focus, so that draw had the mark: 1 px in the
# highlight colour right under the chosen label (Lists: 113..142, the
# text's top 16 + 8).
check("tabs: the focus mark under the chosen label", gt.log.include?([:line, 113, 24, 142, 24, 0xEE]), true)

# Keys: only with the focus, which a click on a tab gave.
check("tabs: the click gave the focus", uit.focused, :tabs)
check("tabs: Left moves and reports", uit.handle(skey(FmrbConst::KEY_LEFT)), :tabs)
check("tabs: to the second", uit.value(:tabs), 1)
uit.handle(skey(FmrbConst::KEY_LEFT))
check("tabs: Left at the first does not wrap", uit.handle(skey(FmrbConst::KEY_LEFT)), nil)
check("tabs: still the first", uit.value(:tabs), 0)
check("tabs: other keys are not the tabs'", uit.handle(skey(82)), nil)
uit.handle(ev(:mouse_down, 210, 55))
uit.handle(ev(:mouse_up, 210, 55))
check("tabs: a button takes the focus away", uit.focused, nil)
check("tabs: and Right does nothing then", uit.handle(skey(FmrbConst::KEY_RIGHT)), nil)
uit.focus(:tabs)
check("tabs: focus by id", uit.focused, :tabs)
check("tabs: Right moves", uit.handle(skey(FmrbConst::KEY_RIGHT)), :tabs)

check("tabs: set_value moves the choice", uit.set_value(:tabs, 2), true)
check("tabs: set_value past the end stays at the last", [uit.set_value(:tabs, 9), uit.value(:tabs)], [false, 2])
uit.move(:tabs, 10, 40, 200, 15)
check("tabs: moved", [tb.x, tb.y, tb.w], [10, 40, 200])
check("tabs: hit follows the move", [tb.hit?(12, 45), tb.hit?(5, 45)], [true, false])
uit.set_visible(:tabs, false)
check("tabs: hidden, not hit", fires(uit, click_seq(20, 55), :tabs), 0)

# The focus mark comes and goes alone: one line, the tabs not drawn again.
gk = FakeGfx.new(1)
uik = FmrbUI.new(FakeApp.new(gk))
uik.tabs(:tabs, 0, 2, 278, 15, ["Find", "Installed", "Lists"])
uik.flush
check("tabs: no mark without the focus", gk.log.any? { |e| e[0] == :line && e[5] == 0xEE }, false)
gk.log.clear
uik.focus(:tabs)
uik.flush
check("tabs: focus draws only the mark", gk.log.reject { |e| e[0] == :present }, [[:line, 7, 24, 30, 24, 0xEE]])
check("tabs: and presents once", gk.count(:present), 1)
gk.log.clear
uik.handle(skey(FmrbConst::KEY_RIGHT))
uik.flush
check("tabs: a move draws the row with the mark under the new choice",
      [gk.log.include?([:line, 45, 24, 98, 24, 0xEE]), gk.log.any? { |e| e[0] == :fill }], [true, true])
gk.log.clear
uik.handle(key(27))
check("tabs: Esc takes the focus", uik.focused, nil)
uik.flush
check("tabs: and only the mark goes, in the tab's ground",
      gk.log.reject { |e| e[0] == :present }, [[:line, 45, 24, 98, 24, 0xFF]])
# Escape as a board sends it: the scancode, no character.
uik.focus(:tabs)
uik.handle(skey(FmrbConst::KEY_ESC))
check("tabs: Esc by its scancode takes the focus too", uik.focused, nil)
uik.flush
gk.log.clear
uik.focus(:tabs)
uik.invalidate_all
uik.flush
check("tabs: focus with a full redraw due draws the row and the mark",
      [gk.log.any? { |e| e[0] == :fill }, gk.log.include?([:line, 45, 24, 98, 24, 0xEE])], [true, true])
gk.log.clear
uik.focus(nil)
uik.move(:tabs, 0, 2, 278, 15)
uik.flush
check("tabs: a move after the focus went draws the whole row, no mark",
      [gk.log.any? { |e| e[0] == :fill }, gk.log.any? { |e| e[0] == :line && e[5] == 0xEE }], [true, false])

# A label shorter than the minimum gets the minimum width, centred.
gm = FakeGfx.new(1)
uim = FmrbUI.new(FakeApp.new(gm))
uim.tabs(:t, 0, 0, 100, 15, ["A", "B"], selected: 1)
uim.flush
check("tabs: narrow labels take the minimum width",
      gm.texts.map { |t| t[1] }, [1 + (24 - 6) / 2, 1 + 26 + (24 - 6) / 2])
check("tabs: selected: chooses", uim.value(:t), 1)

# A text field and the tabs share the focus: one at a time.
gf = FakeGfx.new(1)
uif = FmrbUI.new(FakeApp.new(gf))
uif.tabs(:t, 0, 0, 200, 15, ["One", "Two"])
fld = uif.text_field(:f, 0, 30, 100, 12, "")
uif.focus(:f)
uif.handle(ev(:mouse_down, 50, 15))
uif.handle(ev(:mouse_up, 50, 15))
check("tabs: a tab click takes the focus from a field", [uif.focused, fld.focused?], [:t, false])
uif.handle(key(120))
check("tabs: typing then goes nowhere", fld.field_text, "")

puts(Check.failed.zero? ? "fmrb_ui: all checks passed" : "fmrb_ui: #{Check.failed} FAILED")
exit(Check.failed.zero? ? 0 : 1)
