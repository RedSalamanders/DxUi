- Scrolling feel (plan W5.7): a wheel notch in `ScrollPanel`, `Grid`, `Tree` and `RichTextEditor` animates to an
  accumulated target with the `SpringSpatial` spring instead of jumping, and moves the user's wheel lines; a precision
  touchpad's fraction of a notch moves at once and pixel-exact. `Grid` scrolls by pixel (keys still bring the focused row
  fully into view and land on a row). A touch contact (and a pen without its barrel button) pans `ScrollPanel`, `Grid` and
  `Tree` once it moves 8 DIP along a scrollable axis, taking the gesture from the child it pressed (no click), unless that
  child keeps its drag (a Slider along its axis, a Splitter, a scroller that scrolls that way, text a pen selects); the
  release flings with a least-squares velocity and exponential decay, and an overscroll shows an invertible rubber band
  that springs back. `Grid` and `Tree` press a touch row at its release, so a pan selects nothing. `Grid` and `Tree` keep
  their offsets in `double` (content beyond 2^24 DIP keeps exact row tops; `GridVisibleWorkMetrics::verticalScrollOffsetDip`)
  and paint 16 DIP edge fades over scrolled content (`ThemePalette::scrollEdgeFadeDip`, none in High Contrast). `ComboBox`
  lists and menu popups accumulate wheel fractions into notches and scroll the user's wheel lines of items. Reduced motion
  keeps every scroll immediate. `PointerDetails::timeUs` (additive) carries each pointer sample's time; a window host fills
  it from the pointer's performance count and stamps any event without one.
