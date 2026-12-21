# FmrbUITabs - a row of tabs (FmrbUI#tabs)
#
# Which of a few faces of a window is shown: one tab per label, left to
# right, and the line under them. A tab is outlined, not filled, so it does
# not read as a button. The chosen one is taller, has the highlight along
# its top, stands open to what is under it (the line has a gap there) and
# has the dark ink; the others are lower and faint. The look is the one the
# App Store drew for itself (doc/rack_server N13).
#
# The widget owns its rectangle but paints only the tabs' columns above the
# line, and the line itself across the whole width. What is right of the
# last tab, above the line, is the app's: a small control there (the
# store's reload arrow) is not wiped when the tabs are drawn again, and a
# click there is not the widget's.
#
# Events: a click on a tab chooses it (on release, as every widget acts),
# and Left / Right move the choice while the tabs have the focus (they take
# it when clicked, or from FmrbUI#focus). While they have it, a 1 px line in
# the highlight colour runs under the chosen tab's label (as wide as the
# label, right under it): the same colour a text field's box turns when it
# has the focus. Taking or giving back the focus draws only that line. #handle reports the id only when
# the choice changed; FmrbUI#value is the index, FmrbUI#set_value moves it.
# The ends do not wrap, as an Enum's do not.
#
# The labels are not cut: keep them short enough for the row.
#
# This file is read the first time an app makes tabs (mrbgem.rake's
# lazy_groups, src/lazy_mrblib.c: the first use of the name FmrbUITabs),
# so an app without tabs carries none of it in its VM. For the VM of an app
# that does use them it is kept small: a top-level class (one constant in
# Object; FmrbUI's own table stays as it was), the sizes as literals rather
# than constants of their own, and one Array of widths.
#
# The sizes, at text size 1: 12 px of room around a label and a tab at
# least 24 wide (both times the text size), 2 px between two tabs, the tabs
# not chosen start 2 px lower, and the highlight band is 2 px high.
class FmrbUITabs < FmrbUI::Widget
  def initialize(id, x, y, w, h, labels, selected, gfx, text_size)
    super(id, x, y, w, h, text_size)
    @labels = labels
    @sel = 0
    @press_i = -1
    # Each label's width at this widget's size (fit_widget_text)
    @lab_w = Array.new(labels.size, 0)
    @tabs_w = 0
    @focused = false
    # true: only the focus mark changed since the last draw (draw_widget)
    @mark_only = false
    set_value(selected)
    fit_widget_text(gfx)
  end

  def value; @sel; end

  # Kept to the ends; true only when the choice changed.
  def set_value(v)
    last = @labels.size - 1
    v = last if v > last
    v = 0 if v < 0
    return false if v == @sel
    @sel = v
    @mark_only = false
    @dirty = true
    true
  end

  # Anything else that marks the row (the container's invalidate_all,
  # set_visible, set_enabled; and the flush clearing it) means the whole
  # row is drawn next time, not only the mark.
  def dirty=(v)
    @mark_only = false
    @dirty = v
  end

  def relayout
    @mark_only = false
    nil
  end

  def fit_widget_text(gfx)
    n = @labels.size
    sum = 0
    i = 0
    while i < n
      lw = measure(gfx, @labels[i])
      @lab_w[i] = lw
      sum += tab_w(lw)
      sum += 2 if i > 0
      i += 1
    end
    @tabs_w = sum
    nil
  end

  # Only the tabs: the rest of the row is the app's.
  def hit?(px, py)
    return false if py < @y || py >= @y + @h
    tab_at(px) >= 0
  end

  def press(px, py)
    @press_i = tab_at(px)
    nil
  end

  def release
    @press_i = -1
    nil
  end

  def activate
    return false if @press_i < 0
    set_value(@press_i)
  end

  # The tabs can hold the focus, for Left and Right. The mark under the
  # chosen label shows it; when nothing else is due, only the mark is drawn.
  def focus(on)
    if @focused != on
      @focused = on
      @mark_only = true unless @dirty
      @dirty = true
    end
    true
  end

  def type_key(code, scancode)
    return set_value(@sel - 1) if scancode == FmrbConst::KEY_LEFT
    return set_value(@sel + 1) if scancode == FmrbConst::KEY_RIGHT
    false
  end

  def draw_widget(gfx)
    if @mark_only
      @mark_only = false
      return draw_mark(gfx, @focused ? FmrbUI::C_HIGHLIGHT : @bg)
    end
    ly = @y + @h - 1
    border = FmrbUI::C_BORDER
    gfx.fill_rect(@x, @y, @tabs_w, @h - 1, @bg)
    gfx.draw_line(@x, ly, @x + @w - 1, ly, border)
    th = text_h
    k = FmrbGfx::CORNER_R - 1
    tx = @x
    n = @labels.size
    i = 0
    while i < n
      lw = @lab_w[i]
      tw = tab_w(lw)
      on = (i == @sel)
      top = on ? @y : @y + 2
      r = tx + tw - 1
      # The top corners round as a button's do (FmrbGfx::CORNER_R; at 2 the
      # drawing library leaves out the corner pixel). The bottom stays
      # square: it meets the line.
      gfx.draw_line(tx + k, top, r - k, top, border)
      gfx.draw_line(tx, top + k, tx, ly, border)
      gfx.draw_line(r, top + k, r, ly, border)
      if on
        # The band starts where the top line does, so it follows the corners.
        gfx.fill_rect(tx + k, top, tw - k * 2, 2, FmrbUI::C_HIGHLIGHT)
        gfx.draw_line(tx + 1, ly, r - 1, ly, @bg)
      end
      ink = (on && @enabled) ? FmrbUI::C_TEXT : border
      gfx.draw_text_mixed(tx + (tw - lw) / 2, top + (@h - th) / 2, @labels[i], ink)
      tx += tw + 2
      i += 1
    end
    draw_mark(gfx, FmrbUI::C_HIGHLIGHT) if @focused
    nil
  end

  # The focus mark: one line right under the chosen tab's label, as wide as
  # the label. It lies on the tab's own ground, so c = @bg takes it away.
  private def draw_mark(gfx, c)
    tx = @x
    i = 0
    while i < @sel
      tx += tab_w(@lab_w[i]) + 2
      i += 1
    end
    lw = @lab_w[@sel]
    lx = tx + (tab_w(lw) - lw) / 2
    th = text_h
    my = @y + (@h - th) / 2 + th
    gfx.draw_line(lx, my, lx + lw - 1, my, c)
    nil
  end

  # A tab's width for a label lw wide
  private def tab_w(lw)
    tw = lw + 12 * @ts
    min = 24 * @ts
    tw < min ? min : tw
  end

  # The tab under x, or -1.
  private def tab_at(px)
    tx = @x
    n = @labels.size
    i = 0
    while i < n
      tw = tab_w(@lab_w[i])
      return i if px >= tx && px < tx + tw
      tx += tw + 2
      i += 1
    end
    -1
  end
end
