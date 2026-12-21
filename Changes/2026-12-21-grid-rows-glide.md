- `Grid::SetLayoutTransitionEnabled(true)` (off by default, as on the panels) glides a `Grid`'s rows in view from where
  the last paint drew them to their new places after `NotifyDataChanged` (a sort, an insert, a removal) on
  `spring.spatial`, matched by `GetStableRowId`; rows entering or leaving the view and rows not yet loaded take their
  places at once. Only the picture moves: hit testing, selection, focus, scrolling and UI Automation use the new places
  at once. Reduced motion, a scroll, a resize, a DPI, density, flow direction, row height or column change, a new
  model, more than 128 rows in view, and a hidden, disabled or detached `Grid` draw the change at once. With the setter
  off nothing changes; `sizeof(Grid)` grew by one pointer.
  - Cost: a glide frame repaints the body (the whole view where the body covers more than half of it) and asks the
    model for every row in view again; it allocates nothing.
    A `Grid` with the transition on holds one block of about 6 KB while shown. A class derived from `Grid` does not
    declare its glide frames to UI Automation: while a client listens, each may be followed by a whole publication.
  - An embedded application may retire the `Grid` in `requestPreparation` while its rows glide, also when hiding or
    disabling it, or a new model, a data change or a group toggle, ends the glide. A second change starts every row
    from where it is drawn, also when the glide's frames repainted the body alone.
  - Validation: `DxUi.EmbeddedTests.exe --test-grid-rows-glide all`, and `--test-reset-model-calls` with a glide in
    flight.
