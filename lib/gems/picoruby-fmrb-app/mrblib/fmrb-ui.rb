# FmrbUI - small widget set for apps that draw their own window
#
# Which helper (doc/reference/screen_helpers.md): FmrbGfx draws -- the text
# helpers (FmrbText: measure, fit, wrap) and the rounded button picture
# (FmrbGfx#draw_button) included. FmrbUI operates: the widgets below, made
# once and keeping their state (focus, keys, act on release, theme colours;
# settings and tool screens, shared with the Spinel programs), and
# FmrbUI::HitAreas, the click targets of a screen the app redraws whole
# every time. A widget's text that does not fit is cut with FmrbText.
#
# Goal: make a tool with a screen short to write. Apps used to build their own
# button tables, hit tests and pressed-state drawing; this holds one copy of
# that.
#
# The two rules the implementation is built around (see doc/ui_widgets/plan.md):
#
#   1. Nothing is allocated in the steady state. Widgets are created in
#      on_create; the event and redraw paths allocate nothing at all (no Hash
#      or Array literals, no string interpolation, no keyword arguments). The
#      single exception is the value string a Stepper rebuilds when the user
#      actually changed the value.
#   2. Nothing is drawn per frame. Each widget carries a dirty flag and #flush
#      draws only those, calling present once - and not at all when nothing was
#      dirty.
#
# Iteration is therefore always `while` (a block call costs ~0.4 ms here), the
# widget state lives in instance variables rather than Hashes (so the Spinel
# AOT build keeps concrete types), and no widget stores a callback block
# (Spinel cannot capture the enclosing locals). #handle returns the id of the
# widget the user operated, and the app dispatches with a case.
#
# Coordinates are the app's: the area it owns, (0, 0) at its top-left, which
# is where @gfx draws from and what the pointer events carry
# (doc/codebase_tidy T4). A widget keeps them as given, so a window going
# fullscreen and back moves nothing.
#
# The ground behind the widgets belongs to the app. A widget paints only
# inside itself, in its own bg colour; the hole left by a hidden one is filled
# with that colour too, which is right until the ground is a picture. An app
# whose ground is a wallpaper, a border or a rounded corner passes a
# bg_painter and gets asked to paint the rectangle itself (see #initialize).
#
# What an author has to know (doc/ui_widgets/issues_s3.md keeps the history of
# this list; stage 3 shortened it):
#
#   1. Do not draw every frame -- nothing is drawn from on_update.
#   2. No blocks: dispatch on the id #handle returns.
#   3. Coordinates are the area's, as @gfx draws them. Getting this wrong is no longer
#      silent: a widget outside the area is reported when it is created.
#   4. Hide a widget before the flush that is meant to take it off screen.
#      What replaces it is bg, or the bg_painter if one was given.
#   5. bg: is the colour a widget paints INSIDE itself, not the colour of
#      what is behind it.
#   6. A method called on a base-typed receiver must have a name unique in
#      the whole program (Spinel) -- draw_widget, option_text, paint_bg_rect.
#   7. text_width takes the family explicitly.
#   8. Only if you pass a bg_painter: paint_bg_rect draws that rectangle and
#      nothing else -- no present, no allocation, and it restores any text
#      size or font it changed.
#
# Wiping the user area is NOT on the list any more: clear_user_area redraws
# the window frame and marks the widgets itself.
class FmrbUI
  # Theme colors, resolved once into class constants so no widget carries its
  # own palette.
  C_BG         = FmrbConst::THEME_WINDOW_BG
  C_TEXT       = FmrbConst::THEME_TEXT
  C_TEXT_LIGHT = FmrbConst::THEME_TEXT_LIGHT
  C_HIGHLIGHT  = FmrbConst::THEME_HIGHLIGHT
  C_BORDER     = FmrbConst::THEME_BORDER
  C_BUTTON     = FmrbConst::THEME_BUTTON
  # Ink on a C_TEXT_LIGHT ground (the TextField). The theme's text colour is
  # the ink of the window page, and on a dark page it is light itself: white
  # on white (dark), bright green on white (cyberpunk). So the page's ink is
  # kept only when it is dark -- the same brightness test and threshold the
  # editor uses to tell a dark page (RGB332 weighted 5/9/2, below 45 is
  # dark) -- and otherwise the field takes C_BUTTON, the ink the kit already
  # puts on this ground (a pressed Button, a pressed Stepper arrow): every
  # theme's text_light is its text on the button colour, so the two contrast.
  C_FIELD_TEXT = (((C_TEXT >> 5) & 7) * 5 + ((C_TEXT >> 2) & 7) * 9 +
                  (C_TEXT & 3) * 2) < 45 ? C_TEXT : C_BUTTON

  # Label of a disabled widget on the button colour: halfway between the
  # button colour and its text, channel by channel in RGB332. THEME_BORDER
  # was used before, but the default theme has THEME_BORDER == THEME_BUTTON,
  # so a disabled label vanished into its own button.
  C_DISABLED_TEXT = ((((C_BUTTON >> 5) & 7) + ((C_TEXT_LIGHT >> 5) & 7)) / 2) << 5 |
                    ((((C_BUTTON >> 2) & 7) + ((C_TEXT_LIGHT >> 2) & 7)) / 2) << 2 |
                    (((C_BUTTON & 3) + (C_TEXT_LIGHT & 3)) / 2)

  # Glyph cell height of the mixed renderer at text size 1 (Font0 and
  # misaki_8 are both 8px). A widget multiplies it by its own text size.
  TEXT_H = 8
  # Width of the < and > halves of a Stepper at text size 1.
  STEP_W = 14
  # Every box the kit draws (Button, Toggle, the Stepper's outer corners,
  # the top corners of a tab) is rounded with FmrbGfx::CORNER_R, the radius
  # FmrbGfx#draw_button uses too. The text field and the scrollbar stay
  # square.

  # Where a widget's bg came from (Widget, @bg_from).
  BG_THEME = 0
  BG_CONTAINER = 1
  BG_OWN = 2

  # Common state and geometry. Subclasses add their own contents and drawing.
  class Widget
    attr_reader :id, :x, :y, :w, :h
    attr_accessor :dirty, :enabled, :visible
    # True once flush has actually drawn this widget. Filling the hole a
    # hidden widget left is only right when there was a widget there: one
    # created and hidden before it was ever drawn has no hole, and painting
    # its rectangle is pure damage. The desktop builds every dialog's widgets
    # at (0, 0) in on_create and hides them on the spot, so without this the
    # first flush punched a transparent rectangle through the menu bar --
    # the width of the widest of them, visible for the few frames until the
    # bar was drawn again.
    attr_accessor :shown
    # The colour a widget paints inside itself where it is not glyphs: a
    # Label's box, a Stepper's value field, a Scrollbar's track. FmrbUI sets
    # it from its own bg when the widget is added, so an app on a dark panel
    # does not get white patches.
    #
    # It is not "the colour of what is behind me". Filling the hole left by a
    # hidden widget is the container's job and goes through bg_painter when
    # the app gave one (see FmrbUI#flush).
    #
    # @bg_from says where bg came from, one Integer (Spinel keeps its type,
    # and the widget has no more instance variables than when this was a
    # single boolean):
    #
    #   BG_THEME     the theme's window background, copied from a container
    #                nobody gave a colour. An app restored from a checkpoint
    #                image on a machine under another theme takes that
    #                machine's window background there (follow_theme_ground).
    #   BG_CONTAINER the colour the app gave the container, copied from it.
    #                Carried as it is by a restore.
    #   BG_OWN       the colour the app gave this widget (bg=). Kept by a
    #                restore, and by a later FmrbUI#bg=, which moves the two
    #                above along with the container (take_ground).
    attr_reader :bg

    def bg=(c)
      @bg = c
      @bg_from = BG_OWN
    end

    # The colour the container gives, and whether it is the theme's default:
    # from FmrbUI#add when the widget is added, and from FmrbUI#bg= when the
    # container's colour changes. A widget the app gave its own colour keeps
    # it. Marked for the next flush when it is on screen; a hidden one just
    # keeps the colour for when it is shown. Named apart from bg= because it
    # is called on a base-typed receiver (see draw_widget).
    def take_ground(c, theme)
      return nil if @bg_from == BG_OWN
      @bg = c
      @bg_from = theme ? BG_THEME : BG_CONTAINER
      @dirty = true if @visible
      nil
    end

    # Back to this machine's window background, if the widget's is the
    # theme's default (a restored app, FmrbUI#_checkpoint_ground).
    def follow_theme_ground
      return nil unless @bg_from == BG_THEME
      @bg = C_BG
      @dirty = true
      nil
    end
    # Text scale this widget draws at, fixed when it was created. FmrbUI does
    # not follow whatever size the app happens to be in: a widget measured at
    # one size and drawn at another comes out wrong, and the app changes the
    # size for its own drawing between two flushes (the PicoRuby demo runs
    # pages at sizes 1 to 4). flush sets it per widget and puts the app's
    # size back before it returns.
    def text_size
      @ts
    end

    def initialize(id, x, y, w, h, text_size)
      @id = id
      @x = x
      @y = y
      @w = w
      @h = h
      @ts = text_size
      @dirty = true
      @enabled = true
      @visible = true
      @shown = false
      @bg = C_BG
      @bg_from = BG_THEME
    end

    # Glyph height at this widget's size.
    def text_h
      TEXT_H * @ts
    end

    def place(x, y, w, h)
      @x = x
      @y = y
      @w = w
      @h = h
      @dirty = true
      relayout
      nil
    end

    def hit?(px, py)
      px >= @x && px < @x + @w && py >= @y && py < @y + @h
    end

    # Hooks. The base implementations exist so a call on a mixed widget array
    # always resolves, and so subclasses only override what they use.
    #
    # draw_widget is not called draw on purpose. FmrbUI#flush calls it on a
    # base-typed receiver, and Spinel answers such a call by compiling every
    # method of that name in the whole program -- including GfxBlock#draw,
    # which takes **kwargs and does not compile at all. A widely used method
    # name is a liability under a poly receiver; this one is unique.
    def relayout; nil; end
    def draw_widget(gfx); nil; end
    def press(px, py); @dirty = true; nil; end
    def release; @dirty = true; nil; end
    # Confirm the operation (mouse released on top of the widget). Returns
    # true when the app should be told about it.
    def activate; false; end
    # A scrollbar acts when you press it and keeps acting while you hold,
    # unlike a button, which acts when you let go over it. Everything else
    # answers false and is reported on release as before.
    def fires_on_press?; false; end
    # Which way a held scrollbar is going: -1 up, 0 not held, 1 down.
    def direction; 0; end
    def set_text(text, gfx); nil; end
    # Work out again what the text looks like at the current width (the
    # widget was moved to a different width). Named for the same reason
    # draw_widget is: it is called on a base-typed receiver.
    def fit_widget_text(gfx); nil; end
    def group; nil; end
    def on?; false; end
    def set_on(flag); nil; end
    def value; 0; end
    def set_value(v); false; end
    def set_range(min, max); nil; end
    # Deliberately not called "text": GfxBlock::Recorder has a four-argument
    # #text (an alias of draw_text), and a call on a base-typed receiver picks
    # its candidates by name. Same reason draw is draw_widget.
    def option_text; nil; end
    # TextField only. Named field_text for the same reason option_text is not
    # text: a poly call picks candidates by name and Recorder#text exists.
    def field_text; nil; end
    def set_field_text(t); nil; end
    # Take (true) or give back (false) the focus. Answers whether this
    # widget holds the focus at all: false here, true for a TextField and
    # the tabs (FmrbUI#tabs). The container asks it this way rather than
    # through a method of its own, so a widget set without the tabs carries
    # no more methods than before.
    def focus(on); false; end
    # A key while this widget has the focus: code is the character,
    # scancode the key (FmrbConst::KEY_*). True when the app should be told.
    def type_key(code, scancode); false; end

    # Width of str at this widget's own text size, whatever size the app is
    # in at the moment. FmrbGfx#text_width multiplies by the current size, so
    # divide that back out first; the division is exact, the raw value being
    # base * size. Measuring with :default (not the current family) is on
    # purpose - FmrbUI always draws with the mixed renderer.
    private def measure(gfx, str)
      gfx.text_width(str, :default) / gfx.current_text_size * @ts
    end

    # str as this widget shows it: as it is when its width tw fits in box
    # pixels, otherwise cut by FmrbText#fit_text to room pixels with "..".
    # Only a text wider than its box is touched, so whatever fits is drawn
    # exactly as before. ".." is two Font0 cells, which the mixed renderer
    # has on every machine. Like #measure, the width goes to fit_text at the
    # app's current size (the division by @ts is exact, see #measure).
    private def fit_shown(gfx, str, tw, box, room)
      return str if tw <= box
      gfx.fit_text(str, room / @ts * gfx.current_text_size, "..", nil, :default)
    end

    # Text position for a horizontally centered single line.
    private def center_text(tw)
      @tx = @x + (@w - tw) / 2
      @ty = @y + (@h - text_h) / 2
      nil
    end

    # The ground in the corners a rounded box leaves out: the top and bottom
    # FmrbGfx::CORNER_R rows in bg, before the box is drawn over them. Two
    # fills rather than four corner pieces; the box then covers all but the
    # corners. Same rule as the rest of the widget's inside: bg.
    private def clear_corners(gfx)
      gfx.fill_rect(@x, @y, @w, FmrbGfx::CORNER_R, @bg)
      gfx.fill_rect(@x, @y + @h - FmrbGfx::CORNER_R, @w, FmrbGfx::CORNER_R, @bg)
      nil
    end
  end

  # Static single-line text on the window background.
  class Label < Widget
    attr_reader :text

    # color: the ink, an RGB332 value; negative is the theme's text colour,
    # looked up when drawn so a restore under another theme follows it.
    def initialize(id, x, y, w, h, text, align, gfx, text_size, color)
      super(id, x, y, w, h, text_size)
      @align = align
      @text = text
      @color = color
      fit_widget_text(gfx)
    end

    def set_text(text, gfx)
      return nil if @text == text
      @text = text
      fit_widget_text(gfx)
      @dirty = true
      nil
    end

    # A label has no border: a text wider than the label is cut to its width.
    def fit_widget_text(gfx)
      tw = measure(gfx, @text)
      @show = fit_shown(gfx, @text, tw, @w, @w)
      @tw = tw <= @w ? tw : measure(gfx, @show)
      relayout
    end

    def relayout
      if @align == :center
        @tx = @x + (@w - @tw) / 2
      elsif @align == :right
        @tx = @x + @w - @tw
      else
        @tx = @x
      end
      @ty = @y + (@h - text_h) / 2
      nil
    end

    def draw_widget(gfx)
      gfx.fill_rect(@x, @y, @w, @h, @bg)
      color = @enabled ? (@color < 0 ? C_TEXT : @color) : C_BORDER
      gfx.draw_text_mixed(@tx, @ty, @show, color)
      nil
    end
  end

  # Momentary push button. Inverted while held, reports its id on release.
  class Button < Widget
    attr_reader :text

    def initialize(id, x, y, w, h, text, gfx, text_size, accent)
      super(id, x, y, w, h, text_size)
      @accent = accent
      @text = text
      @pressed = false
      fit_widget_text(gfx)
    end

    def set_text(text, gfx)
      return nil if @text == text
      @text = text
      fit_widget_text(gfx)
      @dirty = true
      nil
    end

    # A text wider than the button is cut to inside its border.
    def fit_widget_text(gfx)
      tw = measure(gfx, @text)
      @show = fit_shown(gfx, @text, tw, @w, @w - 2)
      @tw = tw <= @w ? tw : measure(gfx, @show)
      relayout
    end

    def relayout
      center_text(@tw)
    end

    def press(px, py)
      @pressed = true
      @dirty = true
      nil
    end

    def release
      @pressed = false
      @dirty = true
      nil
    end

    def activate
      true
    end

    def draw_widget(gfx)
      fill = @accent || C_BUTTON
      clear_corners(gfx)
      if @pressed
        gfx.fill_round_rect(@x, @y, @w, @h, FmrbGfx::CORNER_R, C_TEXT_LIGHT)
        gfx.draw_round_rect(@x, @y, @w, @h, FmrbGfx::CORNER_R, C_BORDER)
        gfx.draw_text_mixed(@tx, @ty, @show, fill)
      else
        gfx.fill_round_rect(@x, @y, @w, @h, FmrbGfx::CORNER_R, fill)
        gfx.draw_round_rect(@x, @y, @w, @h, FmrbGfx::CORNER_R, C_BORDER)
        color = @enabled ? C_TEXT_LIGHT : C_DISABLED_TEXT
        gfx.draw_text_mixed(@tx, @ty, @show, color)
      end
      nil
    end
  end

  # On/off button. With a group it behaves as a radio button: activating it
  # switches it on and FmrbUI switches the rest of the group off.
  class Toggle < Widget
    attr_reader :text, :on_text

    def initialize(id, x, y, w, h, text, group, on, on_text, gfx, text_size,
                   accent)
      super(id, x, y, w, h, text_size)
      @accent = accent
      @text = text
      @on_text = on_text
      @group = group
      @on = on
      @pressed = false
      fit_widget_text(gfx)
    end

    def group; @group; end
    def on?; @on; end

    def set_on(flag)
      return nil if @on == flag
      @on = flag
      relayout
      @dirty = true
      nil
    end

    def set_text(text, gfx)
      return nil if @text == text
      @text = text
      fit_widget_text(gfx)
      @dirty = true
      nil
    end

    # Both labels are cut to inside the border, like a Button's.
    def fit_widget_text(gfx)
      tw = measure(gfx, @text)
      @show = fit_shown(gfx, @text, tw, @w, @w - 2)
      @tw = tw <= @w ? tw : measure(gfx, @show)
      ot = @on_text
      if ot
        otw = measure(gfx, ot)
        @on_show = fit_shown(gfx, ot, otw, @w, @w - 2)
        @on_tw = otw <= @w ? otw : measure(gfx, @on_show)
      else
        @on_show = @show
        @on_tw = @tw
      end
      relayout
    end

    def relayout
      if @on && @on_text
        center_text(@on_tw)
      else
        center_text(@tw)
      end
    end

    def press(px, py)
      @pressed = true
      @dirty = true
      nil
    end

    def release
      @pressed = false
      @dirty = true
      nil
    end

    def activate
      if @group
        # Radio behaviour: the pressed one is always the selected one.
        @on = true
      else
        @on = @on ? false : true
      end
      relayout
      @dirty = true
      true
    end

    def draw_widget(gfx)
      label = (@on && @on_text) ? @on_show : @show
      clear_corners(gfx)
      if @on
        # An accent is a saturated colour chosen to mean something, so its
        # text is light; the theme highlight is pale and takes dark text.
        gfx.fill_round_rect(@x, @y, @w, @h, FmrbGfx::CORNER_R, @accent || C_HIGHLIGHT)
        color = @accent ? C_TEXT_LIGHT : C_TEXT
      else
        gfx.fill_round_rect(@x, @y, @w, @h, FmrbGfx::CORNER_R, C_BUTTON)
        color = @enabled ? C_TEXT_LIGHT : C_DISABLED_TEXT
      end
      gfx.draw_round_rect(@x, @y, @w, @h, FmrbGfx::CORNER_R, C_BORDER)
      # Pressed state is an inner border rather than an inversion: inverting
      # would read as the on/off state instead of "you are holding this". It
      # is drawn in the label color because the default theme has
      # THEME_BORDER == THEME_BUTTON, so a border-colored line on an off
      # toggle would be invisible.
      if @pressed && @w > 2 && @h > 2
        gfx.draw_round_rect(@x + 1, @y + 1, @w - 2, @h - 2, FmrbGfx::CORNER_R - 1, color)
      end
      gfx.draw_text_mixed(@tx, @ty, label, color)
      nil
    end
  end

  # "< value >" integer stepper. The pressed half is inverted; the id is
  # reported only when the value actually moved.
  class Stepper < Widget
    attr_reader :value, :min, :max, :step, :text

    def initialize(id, x, y, w, h, value, min, max, step, gfx, text_size)
      super(id, x, y, w, h, text_size)
      @min = min
      @max = max
      @step = step
      @value = clamp(value)
      @gfx = gfx
      @suffix = nil
      @text = build_text
      @pressed = 0
      fit_widget_text(gfx)
    end

    # Unit shown after the number ("%" etc). Usually set once after creation,
    # but it may also carry something that changes with what is loaded (the
    # NSF player puts "/5" there). Unchanged text costs one String compare.
    def suffix=(s)
      return nil if @suffix == s
      @suffix = s
      @text = build_text
      fit_widget_text(@gfx)
      @dirty = true
      nil
    end

    # Move the ends. The value is pulled inside the new range, and the text is
    # rebuilt only if that actually moved it. For a stepper whose range comes
    # from the data (tracks in the loaded file, pages in the open document).
    def set_range(min, max)
      return nil if @min == min && @max == max
      @min = min
      @max = max
      set_value(@value)
      nil
    end

    def set_value(v)
      nv = clamp(v)
      return false if nv == @value
      @value = nv
      @text = build_text
      fit_widget_text(@gfx)
      @dirty = true
      true
    end

    # The value is cut to inside the value box between the arrows (an Enum
    # choice longer than the box would run under them).
    def fit_widget_text(gfx)
      tw = measure(gfx, @text)
      box = @w - arrow_w * 2
      @show = fit_shown(gfx, @text, tw, box, box - 2)
      @tw = tw <= box ? tw : measure(gfx, @show)
      relayout
    end

    # The < and > halves widen with the text, so a stepper asked for text
    # size 2 needs roughly twice the width to keep a value field.
    def arrow_w
      STEP_W * @ts
    end

    def relayout
      aw = arrow_w
      @tx = @x + aw + (@w - aw * 2 - @tw) / 2
      @ty = @y + (@h - text_h) / 2
      nil
    end

    def press(px, py)
      aw = arrow_w
      if px < @x + aw
        @pressed = -1
      elsif px >= @x + @w - aw
        @pressed = 1
      else
        @pressed = 0
      end
      @dirty = true
      nil
    end

    def release
      @pressed = 0
      @dirty = true
      nil
    end

    def activate
      return false if @pressed == 0
      set_value(@value + @step * @pressed)
    end

    def draw_widget(gfx)
      # Value box.
      aw = arrow_w
      mid_x = @x + aw
      mid_w = @w - aw * 2
      clear_corners(gfx)
      # The arrows are rounded boxes reaching FmrbGfx::CORNER_R into the
      # value box, so only their outer corners show round: the value box
      # goes on top and covers their inner ends. Its two fills give the same columns as two
      # outlined boxes side by side (the arrow's edge, then the box's).
      draw_arrow(gfx, @x, @x, "<", @pressed == -1)
      draw_arrow(gfx, @x + @w - aw - FmrbGfx::CORNER_R, @x + @w - aw, ">", @pressed == 1)
      gfx.fill_rect(mid_x - 1, @y, mid_w + 2, @h, C_BORDER)
      gfx.fill_rect(mid_x + 1, @y + 1, mid_w - 2, @h - 2, @bg)
      gfx.draw_text_mixed(@tx, @ty, @show, C_TEXT)
      nil
    end

    # bx: left of the box drawn (FmrbGfx::CORNER_R wider than the arrow),
    # ax: left of the arrow as it shows.
    private def draw_arrow(gfx, bx, ax, glyph, pressed)
      if pressed
        bg = C_TEXT_LIGHT
        fg = C_BUTTON
      else
        bg = C_BUTTON
        fg = @enabled ? C_TEXT_LIGHT : C_DISABLED_TEXT
      end
      aw = arrow_w
      bw = aw + FmrbGfx::CORNER_R
      gfx.fill_round_rect(bx, @y, bw, @h, FmrbGfx::CORNER_R, bg)
      gfx.draw_round_rect(bx, @y, bw, @h, FmrbGfx::CORNER_R, C_BORDER)
      gfx.draw_text_mixed(ax + (aw - 6 * @ts) / 2, @y + (@h - text_h) / 2, glyph, fg)
      nil
    end

    private def clamp(v)
      return @min if v < @min
      return @max if v > @max
      v
    end

    private def build_text
      # The only allocation on an operated path, and only when the value moved.
      @suffix ? "#{@value}#{@suffix}" : "#{@value}"
    end
  end

  # "< choice >" over a fixed table of strings. A Stepper whose value is an
  # index and whose text comes from the table, so nothing is built when the
  # user moves it -- the strings all exist before the app starts. That makes
  # it lighter than Stepper, which has a number to render.
  #
  # The ends do not wrap. A language or a theme that rolls over from the last
  # entry back to the first is easy to overshoot, and there is no undo.
  class Enum < Stepper
    def initialize(id, x, y, w, h, options, index, gfx, text_size)
      @options = options
      last = options.size - 1
      last = 0 if last < 0
      super(id, x, y, w, h, index, 0, last, 1, gfx, text_size)
    end

    # The string on show. #value is its index.
    def option_text
      @options[@value]
    end

    # Called by Stepper#initialize and by every set_value that moved.
    private def build_text
      t = @options[@value]
      t.nil? ? "" : t
    end
  end

  # A vertical scrollbar: two arrow buttons with a track and a thumb between
  # them. Unlike the rest of the set the rect given is the BAR, not the thing
  # being scrolled -- a widget is placed where it is drawn.
  #
  # It knows nothing about the list. Three integers describe the whole job:
  # how many there are, how many fit, and where we are. That is why the seven
  # places in the tree that scrolled something could move onto it without any
  # of them agreeing on what a row is.
  #
  # The app owns the scroll position (its keyboard moves it too); the widget
  # is a view of it. Push it in with set_value, read it back after handle
  # reports.
  class Scrollbar < Widget
    BTN_H = 10       # arrow button height, top and bottom
    MIN_THUMB = 6
    THUMB_R = 3      # corner radius of the thumb
    # No corner to keep free: further than any user area reaches.
    NO_CORNER = 0x3fffffff

    attr_reader :value, :total, :visible_count

    # corner_x, corner_y: where the window's resize corner starts in the
    # user area (FmrbUI passes area - resize_corner), NO_CORNER when the
    # window has none. A bar that runs into that square is drawn and hit
    # only above it, so the frame's resize mark shows and the kernel's
    # resize grab is not under the down arrow. corner_b is the bottom of
    # the user area (NO_CORNER with no corner): a bar that stops on the top
    # of the corner -- cut there, or placed there by the app -- carries its
    # left line on down to it, so the bar does not look open at the bottom.
    def initialize(id, x, y, w, h, total, visible, scroll, corner_x, corner_y,
                   corner_b, gfx, text_size)
      super(id, x, y, w, h, text_size)
      @total = total
      @visible_count = visible
      @value = clamp(scroll)
      @dir = 0
      @corner_x = corner_x
      @corner_y = corner_y
      @corner_b = corner_b
      @bh = h
      relayout
    end

    # The height the bar uses: all of h, or what is left above the resize
    # corner when the bar reaches into it. An app that already stopped the
    # bar above the corner (the log viewer) is not cut a second time.
    def relayout
      bh = @h
      if @x + @w > @corner_x && @y + @h > @corner_y && @corner_y > @y
        bh = @corner_y - @y
      end
      @bh = bh
      nil
    end

    # Nothing to show while everything fits, and nothing to click either --
    # the list underneath should get the event.
    def active?
      @total > @visible_count && @bh > BTN_H * 2 + 4
    end

    def hit?(px, py)
      return false unless active?
      px >= @x && px < @x + @w && py >= @y && py < @y + @bh
    end

    def fires_on_press?; true; end
    def direction; @dir; end

    def set_range(total, visible)
      return nil if @total == total && @visible_count == visible
      @total = total
      @visible_count = visible
      set_value(@value)
      @dirty = true
      nil
    end

    def set_value(v)
      nv = clamp(v)
      return false if nv == @value
      @value = nv
      @dirty = true
      true
    end

    def press(px, py)
      @dir = press_dir(py)
      @dirty = true
      nil
    end

    def release
      @dir = 0
      @dirty = true
      nil
    end

    # One unit per press, the same step the hand-written version took for both
    # the arrows and the track. The app repeats it while direction is not 0.
    def activate
      return false if @dir == 0
      set_value(@value + @dir)
    end

    # One line on the left, two filled arrows and a rounded thumb, with no
    # boxes: a box's right edge sat next to the window border and read as a
    # two-pixel line. The square cut off for the resize corner is left to
    # the frame, but for the left line (corner_line_ext). The whole bar is repainted, so nothing of the old look or
    # the old thumb position stays behind.
    def draw_widget(gfx)
      bh = @bh
      ext = corner_line_ext
      unless active?
        gfx.fill_rect(@x, @y, @w, bh, @bg)
        gfx.fill_rect(@x, @y + bh, 1, ext, @bg) if ext > 0
        return nil
      end
      gfx.fill_rect(@x + 1, @y, @w - 1, bh, @bg)
      gfx.draw_line(@x, @y, @x, @y + bh + ext - 1, C_BORDER)
      draw_arrow(gfx, @y, true, @dir < 0)
      draw_arrow(gfx, @y + bh - BTN_H, false, @dir > 0)
      FmrbUI.draw_scroll_thumb(gfx, @x, @w, thumb_y, thumb_h)
      nil
    end

    # How far the left line goes on below the bar: down to the bottom of the
    # user area when the bar ends on the top of the resize corner and sits
    # over it, 0 otherwise. Only the line: the arrow, the thumb and the hits
    # stay above the corner, and the line is left of the resize mark.
    private def corner_line_ext
      return 0 unless @y + @bh == @corner_y && @x + @w > @corner_x
      e = @corner_b - @corner_y
      e > 0 ? e : 0
    end

    private def max_scroll
      m = @total - @visible_count
      m < 0 ? 0 : m
    end

    private def clamp(v)
      return 0 if v < 0
      m = max_scroll
      v > m ? m : v
    end

    private def track_y; @y + BTN_H; end
    private def track_h; @bh - BTN_H * 2; end

    private def thumb_h
      t = track_h * @visible_count / @total
      t < MIN_THUMB ? MIN_THUMB : t
    end

    private def thumb_y
      m = max_scroll
      return track_y if m == 0
      track_y + (track_h - thumb_h) * @value / m
    end

    # Above the thumb scrolls up, below it scrolls down, same as the arrows.
    private def press_dir(py)
      return -1 if py < track_y
      return 1 if py >= @y + @bh - BTN_H
      ty = thumb_y
      return -1 if py < ty
      return 1 if py >= ty + thumb_h
      0
    end

    # Held arrows fill with the highlight, not with C_TEXT_LIGHT: the app's
    # background is usually the theme's window colour, which IS C_TEXT_LIGHT,
    # and an arrow that goes from white to white says nothing. The highlight
    # reads against a light background and a dark one both. Only the button's
    # area right of the line is filled; the line stays.
    private def draw_arrow(gfx, ay, up, pressed)
      gfx.fill_rect(@x + 1, ay, @w - 1, BTN_H, C_HIGHLIGHT) if pressed
      cx = @x + 1 + (@w - 1) / 2
      if up
        gfx.fill_triangle(cx, ay + 2, cx - 3, ay + 6, cx + 3, ay + 6, C_BORDER)
      else
        gfx.fill_triangle(cx, ay + 7, cx - 3, ay + 3, cx + 3, ay + 3, C_BORDER)
      end
      nil
    end
  end

  # The thumb of a scrollbar whose left line is at x and which is w wide:
  # a rounded fill with no outline, one pixel clear of the line and of the
  # right edge. A class method so the desktop's thumb-only fast path
  # (launcher) draws exactly what the widget draws.
  def self.draw_scroll_thumb(gfx, x, w, ty, th)
    tw = w - 3
    r = Scrollbar::THUMB_R
    r = tw / 2 if r > tw / 2
    r = th / 2 if r > th / 2
    gfx.fill_round_rect(x + 2, ty, tw, th, r, C_BORDER)
    nil
  end

  # One tab's outline, the look of FmrbUI#tabs: its left and right lines
  # from top down to the line under the row (ly), its top line between
  # rounded corners (FmrbGfx::CORNER_R; at 2 the drawing library leaves out
  # the corner pixel). The chosen one (on) has the highlight along its top
  # and opens the line under it to bg, the ground of the tab. The label and
  # the line under the row are the caller's. A class method so the
  # desktop's own tab rows (the Spinel program has no FmrbUITabs) draw what
  # the widget draws.
  def self.draw_tab_shape(gfx, tx, top, tw, ly, on, bg)
    k = FmrbGfx::CORNER_R - 1
    r = tx + tw - 1
    gfx.draw_line(tx + k, top, r - k, top, C_BORDER)
    gfx.draw_line(tx, top + k, tx, ly, C_BORDER)
    gfx.draw_line(r, top + k, r, ly, C_BORDER)
    if on
      # The band starts where the top line does, so it follows the corners.
      gfx.fill_rect(tx + k, top, tw - k * 2, 2, C_HIGHLIGHT)
      gfx.draw_line(tx + 1, ly, r - 1, ly, bg)
    end
    nil
  end

  # One line of typed text. Clicking it takes the focus; typing goes to
  # whichever field has it; Enter reports the id.
  #
  # No blinking caret. A blink would mean drawing every frame, which is the
  # one thing this widget set refuses to do, so the line is simply there
  # while the field has the focus.
  #
  # No arrow keys and no insertion point either. Everything goes on the end
  # and backspace takes from the end, which is what the two places that
  # wanted a field (a filename, a search term) actually do. An editing
  # caret can come when something needs it.
  #
  # Japanese arrives the way it reaches the editor and the shell: a
  # composed (or kana-mode) character comes as its UTF-8 bytes, one
  # key_down per byte. The field collects them and takes the character
  # once it is whole; backspace takes a whole character, never a byte.
  # max counts half-width cells: ASCII and half-width katakana one, any
  # other character two, so a full-width character costs what it shows.
  class TextField < Widget
    BACKSPACE = 8
    ENTER_LF = 10
    ENTER_CR = 13
    ESCAPE = 27

    def initialize(id, x, y, w, h, text, max, gfx, text_size)
      super(id, x, y, w, h, text_size)
      @gfx = gfx
      @max = max
      @focused = false
      @u8_buf = ""
      @u8_need = 0
      set_field_text(text)
    end

    def field_text; @text; end

    def set_field_text(t)
      # dup so the field owns a string it may extend; a literal is frozen.
      @text = t.nil? ? "".dup : t.dup
      @dirty = true
      nil
    end

    def focus(on)
      if @focused != on
        @focused = on
        @dirty = true
      end
      true
    end

    def focused?; @focused; end

    # Clicking the box takes the focus and says nothing: focusing a field is
    # not the same as confirming what is in it, and an app that treats the
    # two alike will act on a half-typed value. Only Enter reports.
    # (The container moves the focus on any hit, so answering false here
    # still focuses.)
    def activate
      false
    end

    # Returns true when the app should be told (Enter). The container turns
    # that into the widget's id. The scancode is not needed: the character
    # says it all.
    def type_key(code, scancode)
      # A byte of a multi-byte character; anything else interrupts a
      # half-built one.
      if code >= 0x80 && code <= 0xFF
        s = utf8_feed(code)
        append(s) if s
        return false
      end
      @u8_need = 0 if @u8_need != 0
      if code == BACKSPACE
        # String#length and [] count UTF-8 characters, so this drops one
        # whole character.
        n = @text.length
        @text = @text[0, n - 1] if n > 0
        @dirty = true
        return false
      end
      return true if code == ENTER_LF || code == ENTER_CR
      return false if code < 32 || code > 126
      append(code.chr)
      false
    end

    def draw_widget(gfx)
      gfx.fill_rect(@x, @y, @w, @h, C_TEXT_LIGHT)
      gfx.draw_rect(@x, @y, @w, @h, @focused ? C_HIGHLIGHT : C_BORDER)
      ty = @y + (@h - text_h) / 2
      gfx.draw_text_mixed(@x + 2, ty, @text, C_FIELD_TEXT)
      if @focused
        cx = @x + 2 + measure(gfx, @text)
        cx = @x + @w - 2 if cx > @x + @w - 2
        gfx.draw_line(cx, ty, cx, ty + text_h - 1, C_FIELD_TEXT)
      end
      nil
    end

    # Put one finished character on the end when it still fits in max.
    private def append(s)
      return nil if cells(@text) + cells(s) > @max
      @text = @text + s
      @dirty = true
      nil
    end

    # Feed one byte of a multi-byte character; returns the finished
    # character or nil while more bytes are needed. Same shape as the
    # shell's and the editor's.
    private def utf8_feed(byte)
      if @u8_need == 0
        if byte >= 0xF0
          need = 3
        elsif byte >= 0xE0
          need = 2
        elsif byte >= 0xC0
          need = 1
        else
          return nil  # a continuation byte with nothing in front of it
        end
        @u8_buf = one_byte(byte)
        @u8_need = need
        return nil
      end
      if byte >= 0xC0
        # A new lead byte: the half-built character is lost, start again.
        @u8_need = 0
        return utf8_feed(byte)
      end
      @u8_buf = @u8_buf + one_byte(byte)
      @u8_need -= 1
      return nil if @u8_need > 0
      s = @u8_buf
      @u8_buf = ""
      s
    end

    private def one_byte(byte)
      s = " ".dup
      s.setbyte(0, byte)
      s
    end

    # Half-width cells str takes: what max is counted in.
    private def cells(str)
      c = 0
      i = 0
      n = str.bytesize
      while i < n
        b = str.getbyte(i)
        if b < 0x80
          c += 1
          i += 1
        elsif b < 0xC0
          i += 1
        elsif b < 0xE0
          c += 2
          i += 2
        elsif b < 0xF0
          # Half-width katakana (U+FF61-U+FF9F, EF BD A1 .. EF BE 9F) is one cell.
          b1 = i + 1 < n ? str.getbyte(i + 1) : 0
          b2 = i + 2 < n ? str.getbyte(i + 2) : 0
          half = b == 0xEF && ((b1 == 0xBD && b2 >= 0xA1) || (b1 == 0xBE && b2 <= 0x9F))
          c += half ? 1 : 2
          i += 3
        else
          c += 2
          i += 4
        end
      end
      c
    end
  end

  # The click targets of a screen the app redraws whole every time (the game
  # tables, the drawing board): clear before drawing, add each target as it
  # is drawn, at(x, y) for a click. It draws nothing -- the picture of a
  # rounded button is FmrbGfx#draw_button -- so a button is two lines, draw
  # it and add it.
  #
  # Not mixed with the widgets above, which are made once and keep their
  # state (pressed look, focus, act on release); a target is only a
  # rectangle, valid until the next clear. The app acts on the press.
  #
  # A target is [id, x, y, w, h, data]: data is whatever the app wants back
  # with the click (nil when not given). The first target that holds the
  # point wins.
  class HitAreas
    def initialize
      @list = []
    end

    def clear
      @list.clear
      self
    end

    def add(id, x, y, w, h, data = nil)
      @list << [id, x, y, w, h, data]
      self
    end

    # The target [id, x, y, w, h, data] at (x, y), or nil.
    def at(x, y)
      i = 0
      while i < @list.size
        b = @list[i]
        return b if x >= b[1] && x < b[1] + b[3] && y >= b[2] && y < b[2] + b[4]
        i += 1
      end
      nil
    end

    # The id of the target at (x, y), or nil.
    def id_at(x, y)
      b = at(x, y)
      b ? b[0] : nil
    end
  end

  # ----------------------------------------------------------------------
  # Container
  # ----------------------------------------------------------------------

  # bg is the colour widgets paint inside themselves (Widget#bg). It defaults
  # to the theme's window background; an app that clears its user area to
  # something else (the monitor's dark panel) passes that instead.
  #
  # bg_painter is who repaints the ground where a widget used to be. Left out,
  # the hole is filled with bg, which is right whenever the ground really is
  # one colour. An app whose ground is a picture -- the desktop's wallpaper,
  # a dialog's border column, the rounded corners of a window -- passes an
  # object answering paint_bg_rect(gfx, x, y, w, h) instead, usually itself.
  # The receiver is variable on purpose: the desktop paints one ground behind
  # its dialogs and another behind the menu bar, and only it can tell them
  # apart.
  #
  # What paint_bg_rect must do: draw that rectangle's ground and nothing more.
  # It must not present (flush does that once), must not allocate (it is
  # called from the steady redraw path), and must put back any text size or
  # font it changed. The name is fixed because the call is made on a variable
  # receiver -- see the note on draw_widget.
  #
  # text_size is the default scale for widgets made from here on; a single
  # widget can override it. It is 1 unless said otherwise, and it is never
  # taken from whatever size the app is in at the time - see Widget#text_size.
  #
  # Left out (a negative bg: says the same), bg is the theme's window
  # background, and @bg_theme remembers that nobody chose it: an app restored
  # from a checkpoint image takes the window background of the machine where
  # it arrived (_checkpoint_ground). A colour passed here is the app's own and
  # is carried as it is. The sentinel is an Integer, not nil, so Spinel keeps
  # the keyword's type.
  #
  # The colour behind the widgets. Settable because an app whose palette can
  # change at runtime (the shell's `color` command) has to move its widgets
  # with it: every widget whose colour is the one it copied from here takes
  # the new one and is drawn with it at the next flush. A widget the app gave
  # its own colour (Widget#bg=) keeps it. A colour set here is the app's own,
  # as one passed as bg: is.
  attr_reader :bg

  def bg=(c)
    @bg = c
    @bg_theme = false
    n = @widgets.size
    i = 0
    while i < n
      @widgets[i].take_ground(c, false)
      i += 1
    end
    c
  end

  def initialize(app, bg: -1, text_size: 1, bg_painter: nil)
    @gfx = app.gfx
    @bg_theme = bg < 0
    @bg = @bg_theme ? C_BG : bg
    @ts = text_size
    @bg_painter = bg_painter
    # Kept for the bounds check in #add. A widget placed outside the area
    # used to just draw somewhere wrong and say nothing.
    @area_w = app.user_area_width
    @area_h = app.user_area_height
    # The resize corner a scrollbar keeps clear of (Scrollbar#relayout).
    # Read once: an app whose window resizes builds its FmrbUI again.
    @corner = app.resize_corner
    @widgets = []
    @pressed = nil
    @focus = nil
    # Tell the app we exist, so clear_user_area can mark the widgets for
    # redraw without the app remembering to call invalidate_all.
    app.attach_ui(self)
  end

  attr_reader :widgets

  # ---- creation (on_create only; keyword arguments are fine here) ----

  # color: the text's RGB332 colour (theme_accent, theme_border ...); left
  # out, the theme's text colour.
  def label(id, x, y, w, h, text, align: :left, text_size: nil, color: -1)
    add(Label.new(id, x, y, w, h, text, align, @gfx,
                  text_size || @ts, color))
  end

  # accent: an RGB332 fill that replaces the theme's button colour, for the
  # rare control whose colour carries meaning (the Yes of a confirm dialog,
  # a transport's Stop). Creation-time only, so nothing is allocated later.
  # Use it sparingly: widgets carrying their own palette is what this set
  # exists to stop.
  def button(id, x, y, w, h, text, text_size: nil, accent: nil)
    add(Button.new(id, x, y, w, h, text, @gfx, text_size || @ts,
                   accent))
  end

  # accent: replaces the highlight used while the toggle is on.
  def toggle(id, x, y, w, h, text, group: nil, on: false, on_text: nil,
             text_size: nil, accent: nil)
    add(Toggle.new(id, x, y, w, h, text, group, on, on_text, @gfx,
                   text_size || @ts, accent))
  end

  def stepper(id, x, y, w, h, value, min, max, step = 1, text_size: nil)
    add(Stepper.new(id, x, y, w, h, value, min, max, step, @gfx,
                    text_size || @ts))
  end

  # One line of typed text. max is how many half-width cells it will take
  # (a full-width character is two).
  def text_field(id, x, y, w, h, text = "", max: 32, text_size: nil)
    add(TextField.new(id, x, y, w, h, text, max, @gfx,
                      text_size || @ts))
  end

  # x, y, w, h are the bar itself. Ten pixels wide is what the rest of the
  # system uses. In a resizable window the bar stops short of the resize
  # corner by itself when it reaches it (Scrollbar#relayout).
  def scrollbar(id, x, y, w, h, total, visible, scroll = 0)
    cx = Scrollbar::NO_CORNER
    cy = Scrollbar::NO_CORNER
    cb = Scrollbar::NO_CORNER
    if @corner > 0
      cx = @area_w - @corner
      cy = @area_h - @corner
      cb = @area_h
    end
    add(Scrollbar.new(id, x, y, w, h, total, visible, scroll, cx, cy, cb,
                      @gfx, @ts))
  end

  # options is an Array of String, read but never written by the widget.
  def enum(id, x, y, w, h, options, index: 0, text_size: nil)
    add(Enum.new(id, x, y, w, h, options, index, @gfx,
                 text_size || @ts))
  end

  # A row of tabs over x, y, w, h: one per label, left to right from x, and
  # the line under them across all of w. The chosen one (selected, an index)
  # stands open to what is under it. Reported when the choice changes;
  # #value is the index. The class (fmrb-uitabs.rb) is read the first time
  # an app makes tabs, so an app without them carries nothing of it. Not in
  # the Spinel programs, which have no tabs.
  #:spinel-strip-begin
  def tabs(id, x, y, w, h, labels, selected: 0, text_size: nil)
    add(FmrbUITabs.new(id, x, y, w, h, labels, selected, @gfx,
                       text_size || @ts))
  end
  #:spinel-strip-end

  # ---- run time (allocates nothing) ----

  # Feed one event. Returns the id of the widget whose operation completed,
  # or nil. A press only updates the pressed look; the id comes on release,
  # and only when the release lands on the same widget.
  def handle(ev)
    t = ev[:type]
    # mouse_move arrives at 30 Hz, so leave before touching anything else.
    # A key costs one more comparison than it did before text fields
    # existed, and only reaches a widget while one has the focus.
    if t != :mouse_down && t != :mouse_up
      return nil if @focus.nil?
      return nil if t != :key_down
      return type_into_focus(ev)
    end
    return nil if ev[:button].to_i != 1
    px = ev[:x].to_i
    py = ev[:y].to_i

    if t == :mouse_down
      i = @widgets.size - 1
      while i >= 0
        w = @widgets[i]
        if w.visible && w.enabled && w.hit?(px, py)
          w.press(px, py)
          @pressed = w
          return w.id if w.fires_on_press? && w.activate
          return nil
        end
        i -= 1
      end
      return nil
    end

    w = @pressed
    return nil if w.nil?
    @pressed = nil
    fired = false
    if w.hit?(px, py)
      set_focus(w)
      # A widget that already acted on the press must not act again here.
      # Without this a single click on a scrollbar arrow scrolled twice --
      # once going down, once coming up -- which is what "too responsive"
      # feels like from the other side of the screen.
      on_press = w.fires_on_press?
      fired = w.activate if on_press == false
    end
    w.release
    return nil if fired == false
    g = w.group
    apply_group(w, g) if g
    w.id
  end

  # Draw every dirty widget and present once. Returns true when anything was
  # drawn. This is the only place that calls present.
  def flush
    return false unless paint
    @gfx.present
    true
  end

  # Draw every dirty widget without presenting, for an app that has more of
  # its picture to draw and presents it all at once. Returns true when
  # anything was drawn.
  #
  # Two passes, holes first. A hole is the ground coming back, and the ground
  # belongs underneath: filled in widget order it landed on top of an earlier
  # widget that overlaps it. Swapping the storage dialog's Yes/No back for
  # Clear/Close did exactly that and cut letters out of the buttons -- and no
  # app could work around it, since reordering the widgets only moves the
  # damage to the other direction of the swap. The second pass costs one more
  # walk of the array and allocates nothing.
  def paint
    n = @widgets.size
    drawn = 0
    i = 0
    while i < n
      w = @widgets[i]
      if w.dirty && w.visible == false
        # The widget is gone; what shows through is the app's business. Only
        # if it was ever there, though: a widget built hidden has left no
        # hole, and painting one is damage (see Widget#shown).
        if w.shown
          p = @bg_painter
          if p
            p.paint_bg_rect(@gfx, w.x, w.y, w.w, w.h)
          else
            @gfx.fill_rect(w.x, w.y, w.w, w.h, @bg)
          end
          w.shown = false
          drawn += 1
        end
        w.dirty = false
      end
      i += 1
    end
    # The app draws its own picture between two flushes and may leave the
    # text size anywhere. Note what it was, draw each widget at its own size,
    # and hand the app's size back. current_text_size is tracked in Ruby, so
    # reading it is free and set_text_size only goes out when it differs.
    saved = @gfx.current_text_size
    size = saved
    i = 0
    while i < n
      w = @widgets[i]
      # Whatever is still dirty here is visible: the pass above took the
      # hidden ones.
      if w.dirty
        ts = w.text_size
        if ts != size
          @gfx.set_text_size(ts)
          size = ts
        end
        w.draw_widget(@gfx)
        w.dirty = false
        # It is on screen now, so the hole it leaves when it goes is real.
        w.shown = true
        drawn += 1
      end
      i += 1
    end
    @gfx.set_text_size(saved) if size != saved
    drawn > 0
  end

  # A restored app (doc/checkpoint, FmrbApp#_checkpoint_restored): the theme
  # colours are this machine's, but a ground copied when the widgets were made
  # is the writing side's. The default ones take this machine's window
  # background; a colour the app chose stays. The app's on_restore draws them.
  def _checkpoint_ground
    @bg = C_BG if @bg_theme
    n = @widgets.size
    i = 0
    while i < n
      @widgets[i].follow_theme_ground
      i += 1
    end
    nil
  end

  # Mark everything on screen for redraw (after clear_user_area or a resize).
  #
  # Hidden widgets are deliberately left alone. A hidden one is repainted
  # with the background so its hole matches what is behind it, which is only
  # wanted for the widget that has just been taken away -- and set_visible
  # already marks that one. Dirtying them all here instead painted a
  # background-coloured rectangle wherever every hidden widget happened to
  # sit: at (0, 0) for anything not yet moved, and over the middle of the
  # screen for a dialog that had been open earlier.
  def invalidate_all
    n = @widgets.size
    i = 0
    while i < n
      w = @widgets[i]
      w.dirty = true if w.visible
      i += 1
    end
    nil
  end

  def find(id)
    n = @widgets.size
    i = 0
    while i < n
      w = @widgets[i]
      return w if w.id == id
      i += 1
    end
    nil
  end

  # Reposition a widget. Coordinates are user-area relative, as at creation.
  def move(id, x, y, w, h)
    t = find(id)
    return nil if t.nil?
    old_w = t.w
    t.place(x, y, w, h)
    # A text cut for the old width is worked out again for the new one. Only
    # when the width moved: the monitor moves rows while running, and
    # measuring allocates.
    t.fit_widget_text(@gfx) if t.w != old_w
    nil
  end

  def on?(id)
    t = find(id)
    t.nil? ? false : t.on?
  end

  def set_on(id, on)
    t = find(id)
    return nil if t.nil?
    t.set_on(on)
    if on
      g = t.group
      apply_group(t, g) if g
    end
    nil
  end

  def set_text(id, text)
    t = find(id)
    return nil if t.nil?
    t.set_text(text, @gfx)
    nil
  end

  def set_value(id, value)
    t = find(id)
    return false if t.nil?
    t.set_value(value)
  end

  def value(id)
    t = find(id)
    t.nil? ? 0 : t.value
  end

  # The string an Enum is showing (its index is #value).
  def option_text(id)
    t = find(id)
    t.nil? ? nil : t.option_text
  end

  # Which way a held scrollbar is going (-1 / 0 / 1), for an app that repeats
  # the scroll while the button is down.
  def direction(id)
    t = find(id)
    t.nil? ? 0 : t.direction
  end

  # Give the focus to a widget by id, or take it away with nil. Only a text
  # field and the tabs can hold it; anything else clears it, which is what
  # clicking a button next to a field should do.
  def focus(id)
    w = id.nil? ? nil : find(id)
    set_focus(w)
    nil
  end

  # id of the widget holding the focus, or nil.
  def focused
    @focus.nil? ? nil : @focus.id
  end

  def field_text(id)
    t = find(id)
    t.nil? ? nil : t.field_text
  end

  def set_field_text(id, text)
    t = find(id)
    return nil if t.nil?
    t.set_field_text(text)
    nil
  end

  def set_range(id, min, max)
    t = find(id)
    return nil if t.nil?
    t.set_range(min, max)
    nil
  end

  def set_enabled(id, flag)
    t = find(id)
    return nil if t.nil?
    if t.enabled != flag
      t.enabled = flag
      t.dirty = true
    end
    nil
  end

  def set_visible(id, flag)
    t = find(id)
    return nil if t.nil?
    if t.visible != flag
      t.visible = flag
      t.dirty = true
    end
    nil
  end

  # Escape gives the focus back to nobody; Enter reports the field, Left
  # and Right the tabs when they moved. The scancode, not the keycode,
  # names the key: the keycode differs between platforms. Escape comes as
  # its scancode: the keymap gives it no character (0), so the character
  # 27 alone never matched on a board or in the sim.
  private def type_into_focus(ev)
    code = ev[:character].to_i
    sc = ev[:scancode].to_i
    if code == TextField::ESCAPE || sc == FmrbConst::KEY_ESC
      set_focus(nil)
      return nil
    end
    w = @focus
    return nil unless w.type_key(code, sc)
    w.id
  end

  # A widget that cannot hold the focus takes it away from whoever had it.
  # Widget#focus(true) both gives it and answers whether it could.
  private def set_focus(w)
    return nil if w == @focus
    nw = (w && w.focus(true)) ? w : nil
    return nil if nw == @focus
    @focus.focus(false) if @focus
    @focus = nw
    nil
  end

  private def add(w)
    w.take_ground(@bg, @bg_theme)
    # Creation only, and creation happens in on_create, so the interpolated
    # string here is not in anybody's steady state. #move deliberately does
    # not check: the monitor calls it while running, and a check there would
    # put a string into the event path.
    if w.x < 0 || w.y < 0 || w.x + w.w > @area_w || w.y + w.h > @area_h
      Log.warn("FmrbUI: widget #{w.id} outside the area (#{w.x},#{w.y},#{w.w},#{w.h})")
    end
    @widgets << w
    w
  end

  # Switch every other member of the group off.
  private def apply_group(widget, g)
    n = @widgets.size
    i = 0
    while i < n
      o = @widgets[i]
      if o != widget && o.group == g && o.on?
        o.set_on(false)
      end
      i += 1
    end
    nil
  end
end
