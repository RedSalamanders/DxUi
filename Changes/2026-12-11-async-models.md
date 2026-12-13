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
  - The Grid asks `RequestRows` for the rows in view with one viewport of overscan each side when a pending row it
    painted lies outside the last want, holds the request until a fast scroll has rested 50 ms, and sends an empty want
    when hidden or removed from its host; nothing is sent to a replaced model. `Grid::NotifyRowStatesChanged` repaints
    only the arrived rows in view and reads nothing; a stale generation (`GetRowRequestGeneration`), a model that is not
    an availability, or a call from another thread is refused. `SetPendingStateText` stores the accessible status text.
  - New counters `lists.gridRowRuns`, `gridRowRequests`, `gridRowArrivals`, `gridStaleArrivals`,
    `gridPlaceholderCells`. A model that does not opt in makes the same calls as before. Not yet: accessibility, the
    Tree, the bar's pulse, tokens and documentation.
  - The Grid's other readers leave a pending or failed row's content alone, one `GetRowRun` per run. Its identity stays
    synchronous: hit testing, selection, ranges, select-all, keyboard navigation and focus are unchanged. The
    animation probe skips pending rows, so a Grid resting on them asks for no frame. A hovered pending row draws hover
    but shows no tooltip, also when it arrives under the pointer; the next pointer move shows it.
  - A press on a pending row selects and focuses it and reads no cell (a pending cell is not a checkbox); a
    double-click activates it; `ToggleCheckboxCell` and the checkbox key refuse it. Ctrl+C with any selected row
    pending or failed is refused: the key stays unhandled, the clipboard keeps what it has, nothing is requested.
  - `InspectFocusedCell` and `IsFocusedCellClipped` answer false for a pending row; `GetCellLayoutMetrics` gives the
    metrics of an empty text cell; `GetVisibleWorkMetrics` counts its cells in the new `visiblePendingCellCount`; the
    debug visual states of a row and a cell report `pending`, `failed` and the placeholder's colours.
  - The Grid keeps its asynchronous-row state in one block allocated for a model that is an `IGridRowAvailability`:
    a Grid without such a model grows by one pointer.
