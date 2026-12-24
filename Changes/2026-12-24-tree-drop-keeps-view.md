- A `Tree` no longer scrolls its view to follow the dragged rows at a reorder drop. When the first row in view is the
  pressed row, a row under it or, with multiple selection, another selected row, the scroll position stays and the rows
  after the dragged rows close the gap, as at a drop of any other row. Before, the view jumped to the place the row was
  dropped at. A first row in view that the drag does not carry still keeps the rows in view where they were.
  - Validation: the `Embedded` suite (a drop of the first row in view, alone, with its children, after a scroll during
    the drag and with two rows selected leaves the scroll position and the rows after the drop line where they were).
