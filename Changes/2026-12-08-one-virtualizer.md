- One virtualizer, first slice (plan W10.1): a private list-extents primitive (`src/Support/ListExtents.h`) holds the
  vertical extents of a list of any length as one default extent and sparse exceptions, in `double` with 64-bit
  indices; its memory follows the exceptions, never the row count, and every query (a row's top, the row at an offset,
  the rows in a viewport with overscan, paging, bringing a row into view, scroll anchoring) costs a logarithm of the
  exceptions. `Tree` now does all its row arithmetic through it with no change of pixels or behaviour: a million-row
  tree scrolls, hit tests, pages and reveals reading only the rows in view and builds no id index when its model
  answers lookups. New: when the application calls `Tree::NotifyDataChanged` after rows were inserted or removed
  above the viewport, the rows in view stay where they were (the first row painted is looked up once by id and the
  offset moves by the distance it moved), unless that row is gone, the tree's own expand or collapse made the change,
  or a wheel spring, fling or pan is moving the list. New counter `lists.listExtentsSteps`. The primitive also snaps
  an offset to an item boundary (at or before, nearest or at or after), aligns a scrollable extent to the next item
  top and gives a resting offset, the rules the `Grid` keeps today. The `ComboBox` popup now places, hit tests, pages,
  reveals and clamps its rows and its scroll bar thumb through the primitive with no change of pixels or behaviour,
  and finds a row's place in its filtered list by a binary search instead of a scan: a paint, a hit test or a key
  reads only the rows it shows, whatever the item count (new counter `popups.comboBoxPopupRowsRead`). `Grid` now
  places, hit tests, pages, reveals, clamps and rests its rows and group headers vertically through the primitive with
  no change of pixels or behaviour; it keeps the extents beside its cached group layout, rebuilds them only when the
  groups, the row count or a height change (new counter `lists.gridRowExtentsBuilds`), and a paint, a hover, a key or
  a scroll step of a million-row grid reads only the rows in view.
  - The menu popup now places, hit tests, clamps, reveals and finds its first painted row through the primitive, over
    rows of different heights and its padding, with no change of pixels or behaviour: its paint, hit test, reveal and
    clamp read a few rows whatever the item count.
  - A `Grid` hover change or paint no longer allocates the list of rows in view or the buffers of the cell it hands
    `GetCellData`: both are reused (the cell itself stays on the caller's stack, so a model that destroys the grid
    may still write it), so a hover frame over cells with no tooltip allocates nothing of DxUi's own, and a model
    that assigns into the cell's strings allocates only while they grow. The reused buffers keep the largest
    capacity a cell needed until the grid is hidden, leaves its host or gets a model; a hover over a cell that has
    a tooltip (an explicit one, or a caption its row clips) hands the host the cell's text with its storage on every
    move, changed or not, and may allocate.
  - A change of the hovered `Grid` row repaints only the row left and the row entered: the controls beside the grid
    are not repainted, with the same pixels as a whole repaint. The grid asks its model only for the cells of the rows
    the repainted region meets: those two rows when rows lie on whole pixels, and at most one neighbour on each side
    more when they lie between pixels (120 or 150 %, a fractional scroll offset). Multiline cell text is now clipped to
    its row, so ink past the cell's insets (stacked marks) no longer reaches the neighbouring rows.
