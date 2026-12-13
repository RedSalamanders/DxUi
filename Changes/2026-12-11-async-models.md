- Asynchronous Grid models, first slice (plan W10.3): a `Grid` model that also derives from the new optional
  `IGridRowAvailability` (`DXUI_HAS_ASYNC_MODELS`, `ModelRowState`, `ModelRowRun`) reports which rows it has; the Grid
  finds it once in `SetModel` and asks one `GetRowRun` per run of rows in a paint. A row that is not Ready keeps its
  identity (ids, counts, groups and columns are read as always) but its `GetCellData` and `GetRowStyle` are never called
  by the paint: it draws its fill, separators, selection, hover and focus, and in each cell a placeholder bar.
  - The bar lies in the cell's content rectangle, 8 DIP high with a 4 DIP radius, 40 to 85 % of the content wide by a
    hash of the row id and column (the same row always draws the same bars), from the leading edge of the column's
    alignment, mirrored right to left; a checkbox column gets a 12 DIP rounded square. Its colour is the row's text
    over the row's fill at 10 % (12 % dark, 25 % selected; `errorText` at 20 % for a failed row), an outline in High
    Contrast. No bar shows before the pending episode is 150 ms old; data that arrives is never delayed.
  - A pending row's bars pulse slowly (`curve.loop`, 2,000 ms): full, half and full opacity again from the instant they
    show, every bar of the Grid in one phase. One step every 50 ms, not every frame, repaints only the rows showing
    pulsing bars and reads and allocates nothing. A failed row's bars stay still; under reduced motion all do, and a
    Grid resting on pending rows asks for no frame.
  - The Grid asks `RequestRows` for the rows in view with one viewport of overscan each side when a pending row it
    painted lies outside the last want, holds the request until a fast scroll has rested 50 ms, and sends an empty want
    when hidden or removed from its host; nothing is sent to a replaced model. `Grid::NotifyRowStatesChanged` repaints
    only the arrived rows in view and reads nothing; a stale generation (`GetRowRequestGeneration`), a model that is not
    an availability, or a call from another thread is refused. `SetPendingStateText` and `SetFailedStateText` store the
  accessible status texts.
  - New counters `lists.gridRowRuns`, `gridRowRequests`, `gridRowArrivals`, `gridStaleArrivals`,
    `gridPlaceholderCells`. A model that does not opt in makes the same calls as before. Not yet: the Tree, tokens and
    documentation.
  - The Grid's other readers leave a pending or failed row's content alone, one `GetRowRun` per run. Its identity stays
    synchronous: hit testing, selection, ranges, select-all, keyboard navigation and focus are unchanged. The
    animation probe skips pending rows, so a Grid resting on them asks for no frame beyond its pulse steps. A hovered
    pending row draws hover but shows no tooltip, also when it arrives under the pointer; the next pointer move shows
    it.
  - A press on a pending row selects and focuses it and reads no cell (a pending cell is not a checkbox); a
    double-click activates it; `ToggleCheckboxCell` and the checkbox key refuse it. Ctrl+C with any selected row
    pending or failed is refused: the key stays unhandled, the clipboard keeps what it has, nothing is requested.
  - `InspectFocusedCell` and `IsFocusedCellClipped` answer false for a pending row; `GetCellLayoutMetrics` gives the
    metrics of an empty text cell; `GetVisibleWorkMetrics` counts its cells in the new `visiblePendingCellCount`; the
    debug visual states of a row and a cell report `pending`, `failed` and the placeholder's colours.
  - UI Automation reads no content of a pending or failed row either (the snapshot, a selected row out of view,
    `GetItem` and a cell's actions), one `GetRowRun` per run. The row keeps its index, id and count; its Name is the
    pending-state text ("Loading" by default), or for a failed row the failed-state text ("Unavailable" by
    default); its cells have no Name, that text as ItemStatus, and no Toggle, Value or RangeValue pattern.
  - Rows that change state in view publish again; only the focused row raises its Name change, when it arrives, fails,
    or is pending again after a failure. No other row, no structure, focus or selection change; rows that become
    pending by scrolling raise nothing.
  - The Grid keeps its asynchronous-row state in one block allocated for a model that is an `IGridRowAvailability`:
    a Grid without such a model grows by one pointer.
