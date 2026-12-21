- A `ColorSwatch` laid out smaller than 8 DIP in either direction (for example given no extent by a `StackPanel`, so
  laid out with height 0) drew its inner swatch inside out, up to 4 DIP outside its bounds, one DIP beyond the margin
  a region frame repaints around a control, so a row of its pixels stayed on screen when the control moved or went. It
  now draws the inner swatch only where its bounds leave it room; a `ColorSwatch` of 8 DIP or more draws what it drew.
  - Validation: `DxUi.EmbeddedTests.exe --test-small-bounds-paint` draws a `ColorSwatch` at heights of 0, 2, 7, 8 and
    40 DIP and widths of 0, 2, 7 and 8 DIP and compares every pixel beyond the bounds and the 3 DIP paint reach with
    the view drawn without it, then takes a sibling out of a `StackPanel` above a swatch of no height and compares the
    view with a whole repaint.
