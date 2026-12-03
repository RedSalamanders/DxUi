- A `Tree` row that slides during an expand or collapse animation no longer lays its text out again on every frame
  (performance and motion plan item W6.3, its open clause). A sliding row's text box was the difference of two moved
  positions, which lands on neighbouring floats (28, 27.9999962, 28.0000038) from frame to frame, and the host's
  retained-layout table keys a layout by its box size, so each variant was a new layout. The `Tree` now draws a row's
  label, icon, badge and expander glyph at the row's moved position with the box size it has at rest (an internal
  origin-and-size form of the host text draw; no public API change), and a row that only moves hits its one layout in
  every frame. On `FX11`, x64 Release, an expand now creates 6 layouts (its 6 new rows) at 30, 60, 144 and 240 Hz on both
  hosts, against 16 to 104 before; a collapse creates only the strings that come into view (at most 7, the rows that slide
  up and the chevron's other glyph), against 6 to 97. The frames are pixel-identical to before: `FX11`'s expand and
  collapse sampled at 25 fixture-clock times each, at 100, 125, 150 and 200 %, on the embedded and the window host, differ
  in 0 pixels. No other fixture phase changes its layout work. New tests `TestRetainedTextLayoutsSlidingTreeRowCreatesOneLayoutPerString`
  (Rendering suite), `TestTreeNominalTextBoxDrawsTheSamePixelsOnWindowHost` (Tree suite) and their embedded twins in the
  `Tree` data path gates; `TestFx11TreeExpandCreatesLayoutsOnlyForNewRows` now checks the whole animation, expand and
  collapse, with W9.5's region release on and off. The receipt commands take `DerivedBox` (and `RegionKeep+DerivedBox`)
  to measure the old box through a test seam.
