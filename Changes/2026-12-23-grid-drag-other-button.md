- Releasing the right mouse button no longer ends a `Grid` drag made with the left button. The drag of a column's edge
  or of a scroll thumb, a header's reorder drag and a header press go on until the left button is released, as a
  `Slider` or a `Splitter` drag does; before, a right click in the middle dropped them. `Grid::OnMouseUp` now returns
  false for every release of the right button; it returned true during a drag. A right click on a row selects it and
  asks for its context menu as before.
  - Validation: the `Grid` suite sends a right click in the middle of each gesture to a window that never takes the
    focus and compares the result with the same drag without it.
