- Scrolling feel (plan W5.7): a wheel notch in `ScrollPanel`, `Grid`, `Tree` and `RichTextEditor` animates to an
  accumulated target with the `SpringSpatial` spring instead of jumping (the exact sum of the notches however long the
  wheel is held; in an embedded view the spring's frames publish UI Automation incrementally, the wake that starts it
  included), and moves the user's wheel lines; a precision touchpad's fraction of a notch moves at once and
  pixel-exact. `Grid` scrolls by pixel (keys still bring the focused row fully into view and land on a row). A touch
  contact (and a pen without its barrel button) pans `ScrollPanel`, `Grid` and `Tree` once it moves 8 DIP along a
  scrollable axis, taking the gesture from the child it pressed (no click), unless that child keeps its drag (a Slider
  along its axis, a Splitter, a scroller that scrolls that way, text a pen selects); the release flings with a
  least-squares velocity and exponential decay, and an overscroll shows an invertible rubber band that springs back; a
  nested scroller at its bound hands the drag to the enclosing one, as the wheel does. `Grid` and `Tree` press a touch
  row at its release, so a pan selects nothing; a sideways swipe is no tap, a touch drag never reorders `Tree` rows, and
  a press that catches moving content activates nothing. A mouse press of any button (in a `RichTextEditor` too) or a
  scroll bar press stops the motion; any key ends a pan inside the range, and a key the list handles also stops its
  wheel spring or fling (a modifier alone does not); a scroller hidden, disabled or removed mid-pan or mid-bounce lands
  inside its range at once, without asking the application's model, and what the application reads
  (`ScrollPanel::GetScrollOffset`, its callback, `GridVisibleWorkMetrics`) stays inside the range while the rubber band
  shows, while anchors (context menus, tooltips, caret and IME rectangles) follow the content as drawn; a grouped `Grid`
  keeps its scroll extent, so a fling frame walks no group, and its body walk visits only the groups in view. `Grid` and
  `Tree` keep their offsets in `double` (content beyond 2^24 DIP keeps exact row tops;
  `GridVisibleWorkMetrics::verticalScrollOffsetDip`) and paint 16 DIP edge fades over scrolled content
  (`ThemePalette::scrollEdgeFadeDip`, none in High Contrast). `ComboBox` lists scroll the user's wheel lines of items
  per notch, a touchpad moving an item per line's share of a notch; menu popups keep one item per notch. Reduced motion
  keeps every scroll immediate. `ScrollPanel` overrides `Tick` and advances its motion in `Panel::Tick`: a subclass that
  overrides `Tick` must call its base class's `Tick` (either), or its wheel, fling and bounce never move the content.
  `PointerDetails::timeUs` (additive) carries each pointer sample's time; a window host fills it from the pointer's
  performance count and stamps any event without one, and the embedded host stamps it from the application's clock.
